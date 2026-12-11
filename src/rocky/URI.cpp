/**
 * rocky c++
 * Copyright 2023 Pelican Mapping
 * MIT License
 */
#define NOMINMAX

#include "URI.h"
#include "Utils.h"
#include "Context.h"
#include "Version.h"
#include "json.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <random>

#ifdef ROCKY_HAS_HTTPLIB
    #ifdef ROCKY_HAS_OPENSSL
        #define CPPHTTPLIB_OPENSSL_SUPPORT
    #endif
    #include <httplib.h>
    
    ROCKY_ABOUT(cpp_httplib, CPPHTTPLIB_VERSION)
    #ifdef OPENSSL_VERSION_STR
        ROCKY_ABOUT(openssl, OPENSSL_VERSION_STR)
    #endif
#endif

#ifdef ROCKY_HAS_CURL
    #include <curl/curl.h>
    ROCKY_ABOUT(curl, LIBCURL_VERSION)
#endif

#define LC "[URI] "

using namespace ROCKY_NAMESPACE;
using namespace ROCKY_NAMESPACE::detail;
using namespace std::chrono_literals;

bool URI::supportsHTTPS()
{
#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
    return true;
#elif defined(ROCKY_HAS_CURL) && !defined(ROCKY_HAS_HTTPLIB)
    const auto* info = curl_version_info(CURLVERSION_NOW);
    return info && (info->features & CURL_VERSION_SSL) != 0;
#else
    return false;
#endif
}

// Adapted from https://oroboro.com/image-format-magic-bytes
std::string
URI::inferContentType(const std::string& buffer)
{
    if (buffer.length() < 16)
        return {};

    if (!strncmp(buffer.c_str(), "<?xml", 5))
        return "text/xml";

    if (!strncmp(buffer.c_str(), "<html", 5))
        return "text/html";

    // .jpg:  FF D8 FF
    // .png:  89 50 4E 47 0D 0A 1A 0A
    // .gif:  GIF87a
    //        GIF89a
    // .tiff: 49 49 2A 00
    //        4D 4D 00 2A
    // .bmp:  BM
    // .webp: RIFF ???? WEBP
    // .ico   00 00 01 00
    //        00 00 02 00 ( cursor files )
    const char* data = buffer.c_str();
    switch (buffer[0])
    {
    case '\xFF':
        return (!strncmp((const char*)data, "\xFF\xD8\xFF", 3)) ? "image/jpg" : "";

    case '\x89':
        return (!strncmp((const char*)data,
            "\x89\x50\x4E\x47\x0D\x0A\x1A\x0A", 8)) ? "image/png" : "";

    case 'G':
        return (!strncmp((const char*)data, "GIF87a", 6) ||
            !strncmp((const char*)data, "GIF89a", 6)) ? "image/gif" : "";

    case 'I':
        return (!strncmp((const char*)data, "\x49\x49\x2A\x00", 4)) ? "image/tif" : "";

    case 'M':
        return (!strncmp((const char*)data, "\x4D\x4D\x00\x2A", 4)) ? "image/tif" : "";

    case 'B':
        return ((data[1] == 'M')) ? "image/bmp" : "";

    case 'R':
        return (!strncmp((const char*)data, "RIFF", 4)) ? "image/webp" : "";
    }


    return { };
}

namespace
{
    static bool httpDebug = ROCKY_NAMESPACE::detail::isEnvVarSet("HTTP_DEBUG");

    std::string inferContentTypeFromFileExtension(const std::string& filename)
    {
        ROCKY_TODO("Map the extension to a known mime type");
        auto dot = filename.find_last_of('.');
        if (dot != std::string::npos)
        {
            auto suffix = toLower(filename.substr(dot + 1));
            if (suffix == "png") return "image/png";
            if (suffix == "jpg" || suffix == "jpeg") return "image/jpeg";
            if (suffix == "tif" || suffix == "tiff") return "image/tiff";
            if (suffix == "gif") return "image/gif";
            if (suffix == "bmp") return "image/bmp";
            if (suffix == "webp") return "image/webp";
            if (suffix == "xml") return "text/xml";
            if (suffix == "html" || suffix == "htm") return "text/html";
            if (suffix == "json") return "application/json";
            if (suffix == "kml") return "application/vnd.google-earth.kml+xml";
            if (suffix == "kmz") return "application/vnd.google-earth.kmz";
            if (suffix == "dds") return "image/dds";
            return "application/octet-stream";
        }
        else
        {
            return "";
        }
    }
    
    struct KeyValuePair
    {
        std::string name;
        std::string value;
    };

    struct HTTPRequest
    {
        std::string url;
        std::vector<KeyValuePair> parameters;
        std::vector<KeyValuePair> headers;
    };

    struct HTTPResponse
    {
        int status;
        std::string data;
        std::vector<KeyValuePair> headers;
    };

    //! Reports the HTTP status and a bounded excerpt of a textual error body. Only 404 is permanently cached.
    Failure httpFailure(int status, std::string_view body, std::string_view fallback)
    {
        std::string message = "HTTP " + std::to_string(status);
        constexpr std::size_t limit = 1024;
        auto excerpt = body.substr(0, limit);
        const bool printable = std::all_of(excerpt.begin(), excerpt.end(), [](unsigned char c) {
            return (c >= ' ' && c != 127) || c == '\r' || c == '\n' || c == '\t';
        });

        if (printable && excerpt.find_first_not_of(" \r\n\t") != std::string_view::npos)
        {
            message += ": ";
            message.append(excerpt);
            if (body.size() > limit)
                message += "...";
        }
        else if (!fallback.empty())
        {
            message += ": ";
            message.append(fallback);
        }

        return Failure(status == 404 ? Failure::ResourceUnavailable : Failure::ServiceUnavailable, message);
    }

    std::string findHeader(const std::vector<KeyValuePair>& headers, const std::string& name)
    {
        for (auto& h : headers)
        {
            if (ciEquals(h.name, name))
                return h.value;
        }
        return {};
    }

    bool split_url(
        const std::string& url,
        std::string& proto_host_port,
        std::string& path,
        std::string& query_text)
    {
        auto pos = url.find_first_of("://");
        if (pos == url.npos)
            return false;

        pos = url.find_first_of('/', pos + 3);
        if (pos == url.npos)
        {
            proto_host_port = url;
        }
        else
        {
            proto_host_port = url.substr(0, pos);
            auto query_pos = url.find_first_of('?', pos);
            if (query_pos == url.npos)
            {
                path = url.substr(pos);
            }
            else
            {
                path = url.substr(pos, query_pos - pos);
                if (query_pos < url.length())
                {
                    query_text = url.substr(query_pos + 1);
                }
            }
        }
        return true;
    }

#ifdef ROCKY_HAS_CURL

    struct stream_object
    {
        void write(const char* ptr, size_t realsize)
        {
            stream.write(ptr, realsize);
        }

        void writeHeader(const char* ptr, size_t realsize)
        {
            std::string header(ptr, realsize);
            // CURL reports every redirect and interim response. Keep only the latest header block.
            if (header.compare(0, 5, "HTTP/") == 0)
            {
                headers.clear();
                return;
            }
            std::size_t colon = header.find_first_of(':');
            if (colon != std::string::npos && colon > 0 && colon < header.length() - 1)
            {
                headers.emplace_back(KeyValuePair{
                    trim(header.substr(0, colon)),
                    trim(header.substr(colon + 1)) });
            }
        }

        std::stringstream stream;
        std::vector<KeyValuePair> headers;
    };

    static size_t stream_object_write_function(void* ptr, size_t size, size_t nmemb, void* data)
    {
        size_t realsize = size * nmemb;
        stream_object* sp = (stream_object*)data;
        sp->write((const char*)ptr, realsize);
        return realsize;
    }

    static size_t stream_object_header_function(void* ptr, size_t size, size_t nmemb, void* data)
    {
        size_t realsize = size * nmemb;
        stream_object* sp = (stream_object*)data;
        sp->writeHeader((const char*)ptr, realsize);
        return realsize;
    }

    //! Consults the caller's cancellation token during transfers, including periods with no incoming data.
    static int curl_progress(void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
    {
        const auto* io = static_cast<const IOOptions*>(data);
        return io && io->canceled() ? 1 : 0;
    }

    //! Owns per-request headers and clears borrowed pointers before a reusable CURL handle outlives their storage.
    struct CURLRequestState
    {
        CURL* handle;
        curl_slist* headers = nullptr;

        //! Detaches per-call state on success, failure, or cancellation; leaves the connection cache reusable.
        ~CURLRequestState()
        {
            curl_easy_setopt(handle, CURLOPT_HTTPHEADER, nullptr);
            curl_easy_setopt(handle, CURLOPT_WRITEDATA, nullptr);
            curl_easy_setopt(handle, CURLOPT_HEADERDATA, nullptr);
            curl_easy_setopt(handle, CURLOPT_ERRORBUFFER, nullptr);
            curl_easy_setopt(handle, CURLOPT_XFERINFODATA, nullptr);
            curl_slist_free_all(headers);
        }
    };

    Result<HTTPResponse> http_get_curl(const HTTPRequest& request, const IOOptions& io)
    {
        // use thread-local clients for connection reuse.
        static thread_local struct Basket {
            CURL* handle = nullptr;
            ~Basket() { if (handle) curl_easy_cleanup(handle); }
        } basket;

        HTTPResponse response{};

        CURL* handle = basket.handle;
        if (!handle)
        {
            handle = curl_easy_init();
            if (!handle)
                return Failure(Failure::ServiceUnavailable, "Failed to initialize CURL");

            basket.handle = handle;
        }

        // Restore default options (including CA paths) between requests while retaining cached connections.
        curl_easy_reset(handle);
        curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, stream_object_write_function);
        curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, stream_object_header_function);
        curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 5L);
        curl_easy_setopt(handle, CURLOPT_FILETIME, 1L);
        curl_easy_setopt(handle, CURLOPT_USERAGENT, "rocky/" ROCKY_VERSION_STRING);

        // Request automatic decompression for all encodings supported by this CURL build.
        curl_easy_setopt(handle, CURLOPT_ENCODING, "");
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
        curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
        if (!io.networkCAFile.empty())
        {
            curl_easy_setopt(handle, CURLOPT_CAINFO, io.networkCAFile.c_str());
        }
#ifdef CURLSSLOPT_NATIVE_CA
        else
        {
            // Also use platform roots where supported, including OpenSSL builds on Windows.
            curl_easy_setopt(handle, CURLOPT_SSL_OPTIONS, static_cast<long>(CURLSSLOPT_NATIVE_CA));
        }
#endif

        CURLRequestState state{ handle };

        //todo: authentication
        //todo: proxy server

        // request headers:
        for (auto& h : request.headers)
        {
            std::string header = h.name + ": " + h.value;
            auto* headers = curl_slist_append(state.headers, header.c_str());
            if (!headers)
                return Failure(Failure::ServiceUnavailable, "Failed to allocate HTTP headers");
            state.headers = headers;
        }
        curl_easy_setopt(handle, CURLOPT_HTTPHEADER, state.headers);
        curl_easy_setopt(handle, CURLOPT_URL, request.url.c_str());

        stream_object so;
        curl_easy_setopt(handle, CURLOPT_WRITEDATA, (void*)&so);
        curl_easy_setopt(handle, CURLOPT_HEADERDATA, (void*)&so);

        char errorBuf[CURL_ERROR_SIZE];
        errorBuf[0] = 0;
        curl_easy_setopt(handle, CURLOPT_ERRORBUFFER, (void*)errorBuf);

        curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, (long)io.networkConnectionTimeout.count());
        curl_easy_setopt(handle, CURLOPT_LOW_SPEED_LIMIT, 1L);
        curl_easy_setopt(handle, CURLOPT_LOW_SPEED_TIME, (long)io.networkReadTimeout.count());
        curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, curl_progress);
        curl_easy_setopt(handle, CURLOPT_XFERINFODATA, &io);

        CURLcode result = CURLE_OK;
        std::random_device device;
        std::default_random_engine engine(device());
        std::uniform_real_distribution distribution;

        auto t0 = std::chrono::steady_clock::now();

        auto max_attempts = std::max(1u, io.maxNetworkAttempts);
        unsigned attempts = 0;
        while(attempts++ < max_attempts)
        {
            if (io.canceled())
                return Failure_OperationCanceled;

            if (attempts > 1)
            {
                auto delay = 1000ms * std::pow(2, attempts + distribution(engine));
                const auto deadline = std::chrono::steady_clock::now() + delay;
                while (std::chrono::steady_clock::now() < deadline)
                {
                    if (io.canceled())
                        return Failure_OperationCanceled;
                    std::this_thread::sleep_for(50ms);
                }
            }

            if (io.canceled())
                return Failure_OperationCanceled;

            // A timed-out attempt can leave partial data and headers. Only publish the final attempt's response.
            so.stream.str("");
            so.stream.clear();
            so.headers.clear();
            response.status = 0;
            errorBuf[0] = 0;
            result = curl_easy_perform(handle);

            if (io.canceled())
                return Failure_OperationCanceled;

            if (result == CURLE_COULDNT_CONNECT || result == CURLE_OPERATION_TIMEDOUT)
            {
                continue;
            }

            long status = 0;
            curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
            response.status = static_cast<int>(status);

            if (response.status == 429) // TOO MANY REQUESTS (rate limiting)
            {
                continue;
            }

            break;
        }

        //curl_easy_cleanup(handle);

        if (result == CURLE_OK)
        {
            response.data = so.stream.str();
            response.headers = so.headers;

            auto t1 = std::chrono::steady_clock::now();
            if (httpDebug)
            {
                auto dur_ms = 1e-6 * (double)(t1 - t0).count();
                auto ct = findHeader(response.headers, "Content-Type");
                if (ct.empty()) ct = "unknown";
                auto cachestatus = findHeader(response.headers, "Cf-Cache-Status");
                if (cachestatus.empty())
                    cachestatus = findHeader(response.headers, "X-Cache");
                Log()->info(LC "({} {:4d}ms {:6d}b {}) HTTP GET {} ({})", response.status, (int)dur_ms, response.data.size(), ct, request.url, cachestatus);
            }

            if (io.canceled())
                return Failure_OperationCanceled;

            if (response.status != 200)
            {
                return httpFailure(response.status, response.data, response.status == 404 ? request.url : std::string_view{});
            }
        }
        else
        {
            return Failure(Failure::ServiceUnavailable, errorBuf);
        }

        return response;
    }
#endif

#ifdef ROCKY_HAS_HTTPLIB
    Result<HTTPResponse> http_get_httplib(const HTTPRequest& request, const IOOptions& io)
    {
        httplib::Headers headers;

        for (auto& h : request.headers)
        {
            headers.insert(std::make_pair(h.name, h.value));
        }

        // insert a default User-Agent unless the user passed one in.
        if (headers.count("User-Agent") == 0)
        {
            headers.insert(std::make_pair("User-Agent", "rocky/" ROCKY_VERSION_STRING));
        }

        std::string proto_host_port;
        std::string path;
        std::string query_text;

        if (!split_url(request.url, proto_host_port, path, query_text))
            return Failure_ConfigurationError;

        httplib::Params params;
        httplib::detail::parse_query_text(query_text, params);

        HTTPResponse response;

        try
        {
            // use thread-local clients so we can do keep-alive for high performance
            static thread_local httplib::Client client("");
            static thread_local std::string last_proto_host_port;
            static thread_local std::string last_ca_file;

            if (proto_host_port != last_proto_host_port || io.networkCAFile != last_ca_file)
            {
                client = httplib::Client(proto_host_port);
                last_proto_host_port = proto_host_port;
                last_ca_file = io.networkCAFile;
            }

            // follow redirects
            client.set_follow_location(true);

#ifdef CPPHTTPLIB_OPENSSL_SUPPORT
            client.enable_server_certificate_verification(true);
            client.enable_server_hostname_verification(true);
            if (!io.networkCAFile.empty())
                client.set_ca_cert_path(io.networkCAFile);
#endif

            // ask the server to keep the connection alive
            client.set_keep_alive(true);

            // connection timeout
            client.set_connection_timeout((time_t)io.networkConnectionTimeout.count());
            client.set_read_timeout((time_t)io.networkReadTimeout.count());

            unsigned max_attempts = std::max(1u, io.maxNetworkAttempts);

            unsigned tooManyRequestsCount = 0;
            std::random_device device;
            std::default_random_engine engine(device());
            std::uniform_real_distribution distribution;

            // in-flight cancelation detector ... I don't think this actually works.
            // I put a logger in here are it never prints :)
            auto progress = [&](size_t current, size_t total) -> bool
                {
                    return !io.canceled();
                };

            for(;;)
            {
                if (io.canceled())
                    return Failure_OperationCanceled;
                
                auto t0 = std::chrono::steady_clock::now();
                auto res = client.Get(path, params, headers, progress);
                auto t1 = std::chrono::steady_clock::now();

                if (res) // means we got a response form the server
                {
                    if (httpDebug)
                    {
                        auto dur_ms = 1e-6 * (double)(t1 - t0).count();
                        auto cti = res->headers.find("Content-Type");
                        auto ct = cti != res->headers.end() ? cti->second : "unknown";
                        auto cacahestatusi = res->headers.find("Cf-Cache-Status");
                        auto cachestatus = cacahestatusi != res->headers.end() ? cacahestatusi->second : "";
                        if (cachestatus.empty()) {
                            auto xcachei = res->headers.find("X-Cache");
                            cachestatus = xcachei != res->headers.end() ? xcachei->second : "";
                        }
                        Log()->info(LC "({} {:4d}ms {:6d}b {}) HTTP GET {} ({})", res->status, (int)dur_ms, res->body.size(), ct, request.url, cachestatus);
                    }

                    if (res->status == 429) // TOO MANY REQUESTS (rate limiting)
                    {
                        if (--max_attempts > 0)
                        {
                            // random delay should avoid many requests failing at once, then waiting and retrying all at the same time and failing again
                            auto delay = 1000ms * std::pow(2, tooManyRequestsCount++ + distribution(engine));
                            Log()->debug(LC + std::string(httplib::status_message(res->status)) + " with " + proto_host_port + "; retrying with delay of " + std::to_string(delay.count()) + "ms... ");
                            if (!io.canceled())
                                std::this_thread::sleep_for(delay);
                            continue;
                        }
                        else
                        {
                            Log()->info(LC + std::string("Retries exhausted with ") + proto_host_port + path);
                        }
                    }
                    if (res->status != 200)
                    {
                        return httpFailure(res->status, res->body, httplib::status_message(res->status));
                    }

                    response.status = res->status;

                    for (auto& h : res->headers)
                        response.headers.emplace_back(KeyValuePair{ h.first, h.second });

                    response.data = std::move(res->body);

                    break;
                }

                else // unable to get a response from the server
                {
                    if (httpDebug)
                    {
                        Log()->info(LC "(---) HTTP GET {:.2} ({})", request.url, httplib::to_string(res.error()));
                    }

                    constexpr auto unrecoverable = [](httplib::Error error) {
                        return
                            //error == httplib::Error::ExceedRedirectCount ||
                            error == httplib::Error::SSLLoadingCerts ||
                            error == httplib::Error::SSLServerVerification ||
                            error == httplib::Error::SSLServerHostnameVerification ||
                            error == httplib::Error::UnsupportedMultipartBoundaryChars ||
                            error == httplib::Error::Compression;
                        };

                    if (unrecoverable(res.error()))
                    {
                        return Failure(Failure::ServiceUnavailable, httplib::to_string(res.error()));
                    }

                    // retry on a missing connection
                    if (httpDebug)
                    {
                        Log()->info(LC + httplib::to_string(res.error()) + " with " + proto_host_port + "; retrying..");
                    }

                    if (io.canceled())
                        return Failure_OperationCanceled;

                    if (--max_attempts == 0)
                    {
                        return Failure(Failure::ServiceUnavailable, httplib::to_string(res.error()));
                    }

                    std::this_thread::sleep_for(1s);
                }
            }

        }
        catch (std::exception& ex)
        {
            return Failure(Failure::GeneralError, ex.what());
        }

        return response;
    }
#endif

    Result<HTTPResponse> http_get(const HTTPRequest& request, const IOOptions& io)
    {
#if defined(ROCKY_HAS_HTTPLIB)
        return http_get_httplib(request, io);
#elif defined(ROCKY_HAS_CURL)
        return http_get_curl(request, io);
#else
        return Failure(Failure::ServiceUnavailable, "HTTP not supported without curl or httplib");
#endif
    }
}

//------------------------------------------------------------------------

URI::Stream::Stream(std::shared_ptr<std::istream> s) :
    _in(s)
{
    //nop
}

std::string
URI::Stream::to_string()
{
    ROCKY_SOFT_ASSERT_AND_RETURN(valid(), "");

    std::string s;
    std::ostringstream os;
    os << _in->rdbuf();
    return os.str();
}

URI::URI(const std::string& location, const URI::Context& context)
{
    set(location, context);
}

void
URI::set(std::string_view location, const URI::Context& context)
{
    std::string location_to_use(location);

    if (startsWith(location, "file://", false))
        _baseURI = location.substr(7);
    else
        _baseURI = location;

    _context = context;
    _fullURI = _baseURI;

    bool absolute_location =
        std::filesystem::path(_baseURI).is_absolute() ||
        toLower(_baseURI).substr(0, 7) == "http://" ||
        toLower(_baseURI).substr(0, 8) == "https://";

    // resolve a relative path using the referrer
    if (!absolute_location && !context.referrer.empty())
    {
        std::string referrer = context.referrer;

        // strip the network protocol if there is one
        std::string protocol;
        if (URI(referrer).isRemote())
        {
            auto pos = referrer.find_first_of('/');
            if (pos != std::string::npos)
            {
                protocol = referrer.substr(0, pos + 1);
                referrer = referrer.substr(pos + 1);
            }
        }

        std::filesystem::path p(referrer, std::filesystem::path::generic_format);
        p = p.remove_filename() / _baseURI;
        p = weakly_canonical(p);
        _fullURI = p.generic_string();

        // re-prepend the network protocol if necessary
        if (!protocol.empty())
        {
            _fullURI = protocol + _fullURI;
        }
    }

    findRotation();
}

void
URI::findRotation()
{
    if (isRemote())
    {
        auto i0 = _fullURI.find_first_of('[');
        if (i0 != std::string::npos)
        {
            auto i1 = _fullURI.find_first_of(']', i0);
            if (i1 != std::string::npos)
            {
                _r0 = i0;
                _r1 = i1;
            }
        }
    }
}


auto URI::read(const IOOptions& io) const -> Result<URIResponse>
{
    // protect against multiple threads trying to read the same URI at the same time
    detail::ScopedGate<std::string> gate(io.services().uriGate, full());

    // URL-only caches cannot distinguish responses selected by request headers.
    const bool shareResponse = _context.headers.empty();
    if (shareResponse && io.services().contentCache)
    {
        auto cached = io.services().contentCache->get(full());
        if (cached.has_value() && cached->ok())
        {
            Result<URIResponse> result(cached->value());
            result->fromCache = true;
            return result;
        }
    }

    Content content;

    // check the dead pool, if available.
    if (shareResponse && io.services().deadpool)
    {
        if (auto r = io.services().deadpool->get(full()))
        {
            return r.value();
        }
    }

    auto t0 = std::chrono::steady_clock::now();

    if (std::filesystem::exists(full()))
    {
        auto contentType = inferContentTypeFromFileExtension(full());

        std::ifstream in(full(), std::ios::binary);
        if (in)
        {
            in.seekg(0, std::ios::end);
            const auto size = (std::size_t)in.tellg();
            content.data = std::string(size, '\0');
            in.seekg(0, std::ios::beg);
            in.read(content.data.data(), (std::streamsize)size);
            in.close();
            content.type = contentType;
        }
        in.close();
    }

    else if (isRemote())
    {
        HTTPRequest request{ full() };

        for(auto& header : _context.headers)
        {
            request.headers.push_back({ header.first, header.second });
        }

        // resolve a rotation:
        static int rotator = 0;
        if (_r0 != std::string::npos && _r1 != std::string::npos)
        {
            replaceInPlace(
                request.url,
                request.url.substr(_r0, _r1 - _r0 + 1),
                request.url.substr(_r0 + 1 + (rotator++ % (_r1 - _r0 - 1)), 1));
        }

        // make the actual request:
        auto r = http_get(request, io);

        if (r.failed())
        {
            // if the error is unrecoverable, deadpool it.
            if (shareResponse && io.services().deadpool && r.error().type == Failure::ResourceUnavailable)
            {
                io.services().deadpool->put(full(), r.error());
            }

            return r.error();
        }

        std::string contentType = findHeader(r.value().headers, "Content-Type");

        if (contentType.empty())
        {
            contentType = inferContentType(r.value().data);
        }

        if (contentType.empty())
        {
            auto p = request.url.find_first_of('?');
            auto url_path = p != std::string::npos ? request.url.substr(0, p) : request.url;
            contentType = inferContentTypeFromFileExtension(url_path);
        }

        content.type = std::move(contentType);
        content.data = std::move(r.value().data);
    }
    else
    {
        return Failure(Failure::ResourceUnavailable, full());
    }

    auto t1 = std::chrono::steady_clock::now();
    content.timestamp = std::chrono::system_clock::now();

    if (shareResponse && io.services().contentCache)
    {
        io.services().contentCache->put(full(), Result<Content>(content));
    }

    return URIResponse(content, t1 - t0);
}

bool
URI::isRemote() const
{
    auto temp = trim(toLower(_fullURI));
    return
        startsWith(temp, "http://") ||
        startsWith(temp, "https://");
}

void
URI::setReferrer(const std::string& value)
{
    _context.referrer = value;
    set(_baseURI, _context);
}

#include "json.h"
namespace ROCKY_NAMESPACE
{
    void to_json(json& j, const URI& obj)
    {
        if (obj.context().referrer.empty() && obj.context().headers.empty())
        {
            j = obj.base();
        }
        else
        {
            j = json::object();
            set(j, "href", obj.base());

            if (obj.context().headers.empty() == false) {
                auto headers = json::array();
                for (auto& h : obj.context().headers) {
                    headers.push_back({ h.first, h.second });
                }
                j["headers"] = headers;
            }
        }
    }

    void from_json(const json& j, URI& obj)
    {
        if (j.is_string())
        {
            obj = URI(get_string(j));
        }
        else
        {
            std::string base, referrer;
            get_to(j, "href", base);
            get_to(j, "referrer", referrer);
            URI::Context context{ referrer };
            if (j.contains("headers")) {
                auto headers = j.at("headers");
                if (headers.is_array()) {
                    // Match the array of [name, value] pairs written by to_json.
                    context.headers = headers.get<URI::Headers>();
                }
            }
            obj = URI(base, context);
        }
    }

    void to_json(json& j, const Hyperlink& obj)
    {
        j = json::object();
        set(j, "href", obj.href);
        set(j, "text", obj.text);    
    }

    void from_json(const json& j, Hyperlink& obj)
    {
        get_to(j, "href", obj.href);
        get_to(j, "text", obj.text);
    }
}

// specializations from json.h

bool ROCKY_NAMESPACE::get_to(const json& obj, const char* name, URI& var, const IOOptions& io)
{
    bool ok = get_to(obj, name, var);
    if (ok && io.referrer.has_value())
        var.setReferrer(io.referrer.value());
    return ok;
}
bool ROCKY_NAMESPACE::get_to(const json& obj, const char* name, rocky::option<URI>& var, const IOOptions& io)
{
    bool ok = get_to(obj, name, var);
    if (ok && io.referrer.has_value())
        var->setReferrer(io.referrer.value());
    return ok;
}
