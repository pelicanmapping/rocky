/**
 * rocky c++
 * Copyright 2026 Pelican Mapping
 * MIT License
 */

/**
* THE DEMO APPLICATION is an ImGui-based app that shows off all the features
* of the Rocky Application API. We intend each "Demo_*" include file to be
* both a unit test for that feature, and a reference for writing your own code.
*/

#include <rocky/rocky.h>
#include <rocky/rocky_imgui.h>
#include <vsg/core/Exception.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <string_view>

using namespace ROCKY_NAMESPACE;

#include "Demo_Map.h"
#include "Demo_Line.h"
#include "Demo_Mesh.h"
#include "Demo_Polygon.h"
#include "Demo_Point.h"
#include "Demo_Model.h"
#include "Demo_Label.h"
#include "Demo_Widget.h"
#include "Demo_Decal.h"
#include "Demo_Overlay.h"
#ifdef ROCKY_HAS_SLUGHORN
#include "Demo_SlugOverlay.h"
#endif
#include "Demo_LineFeatures.h"
#include "Demo_PolygonFeatures.h"
#include "Demo_LabelFeatures.h"
#include "Demo_Camera.h"
#include "Demo_Serialization.h"
#include "Demo_Environment.h"
#include "Demo_Views.h"
#include "Demo_RTT.h"
#include "Demo_Stats.h"
#include "Demo_Geocoder.h"
#include "Demo_Terrain.h"
#include "Demo_Simulation.h"
#include "Demo_TrackHistory.h"
#include "Demo_Decluttering.h"
#include "Demo_GeoTransform.h"
#include "Demo_SceneGraphInspector.h"
#include "Demo_NodePager.h"
#include "Demo_FeatureBuilder.h"
#include "Demo_MVTFeatures.h"
#include "Demo_DrawComponent.h"
#include "Demo_ElevationSampler.h"
#include "Demo_Picking.h"
#include "Demo_Screenshot.h"
#include "Demo_Synchro.h"
#include "Demo_OrderedRendering.h"
#include "Demo_FrustumGrid.h"
#include "Demo_Clamping.h"
#include "Demo_WindowHUD.h"


template<class T>
int layerError(T layer)
{
    rocky::Log()->warn("Problem with layer \"" + layer->name() + "\" : " + layer->status().message);
    return -1;
}

auto Demo_About = [](Application& app)
{
    for (auto& about : rocky::ContextImpl::about())
    {
        ImGui::TextUnformatted(about.c_str());
    }
};

struct Demo
{
    std::string name;
    std::function<void(Application&)> function;
    std::vector<Demo> children;
};

std::vector<Demo> demos =
{
    Demo{ "Map", Demo_Map },
    Demo{ "ECS Components", {},
    {
        Demo{ "Line", {}, {
            Demo{ "Line - Absolute position", Demo_Line_Absolute },
            Demo{ "Line - Relative position", Demo_Line_Relative },
            Demo{ "Line - Per-vertex colors", Demo_Line_Per_Vertex_Colors },
            Demo{ "Line - Sharing", Demo_Line_Shared },
            Demo{ "Line - Dynamic allocation", Demo_Line_Dynamic_Allocation_Test }
        } },
        Demo{ "Mesh", {}, {
            Demo{ "Mesh - Absolute position", Demo_Mesh_Absolute },
            Demo{ "Mesh - Relative position", Demo_Mesh_Relative },
            Demo{ "Mesh - Texturing", Demo_Mesh_Textured },
            Demo{ "Mesh - Sharing", Demo_Mesh_Shared },
            Demo{ "Mesh - Blending", Demo_Mesh_Blending },
            Demo{ "Mesh - Lighting", Demo_Mesh_Lighting }
        } },
        Demo{ "Polygon", Demo_Polygon },
        Demo{ "Point", Demo_Point },
        Demo{ "Label", Demo_Label },
        Demo{ "Widget", Demo_Widget },
        Demo{ "Model", Demo_Model },
        Demo{ "Decal", {}, {
            Demo{ "Orthographic", Demo_Decal_Orthographic },
            Demo{ "Perspective", Demo_Decal_Perspective },
            Demo{ "Projector", Demo_Decal_Projector },
            Demo{ "Stamper", Demo_Decal_Stamper }
        } }
    } },
    Demo{ "GIS", {},
    {
        Demo{ "Polygon features", Demo_PolygonFeatures },
        Demo{ "Line features", Demo_LineFeatures },
        Demo{ "Labels from features", Demo_LabelFeatures },
        Demo{ "Vector tiles", Demo_MVTFeatures },
        Demo{ "Feature builder", Demo_FeatureBuilder }
    } },
    Demo{ "Simulation", {},
    {
        Demo{ "Simulated platforms", Demo_Simulation },
        Demo{ "Track histories", Demo_TrackHistory }
    } },
    Demo{ "Decluttering", Demo_Decluttering },
    Demo{ "Elevation query", Demo_ElevationSampler },
    Demo{ "Picking", Demo_Picking },
    Demo{ "Camera", Demo_Camera },
    Demo{ "Views", Demo_Views },
    Demo{ "Terrain", Demo_Terrain },
    Demo{ "VSG Nodes", {},
    {
        Demo{ "GeoTransform", Demo_GeoTransform },
        Demo{ "NodePager", Demo_NodePager }
    } },
    Demo{ "Sandbox", {},
    {
        Demo{ "Clamping", Demo_Clamping },
        Demo{ "Drawing", Demo_Draw },
        Demo{ "Forward+", Demo_FrustumGrid },
        Demo{ "Geocoding", Demo_Geocoder },
        Demo{ "Ordered rendering", Demo_OrderedRendering },
        Demo{ "Overlays", {}, {
            Demo{ "Overlay geometry (absolute)", Demo_Overlay_Absolute },
            Demo{ "Overlay geometry (relative)", Demo_Overlay_Relative },
#ifdef ROCKY_HAS_SLUGHORN
            Demo{ "Raster vs Vector", Demo_SlugOverlay },
#endif
        } },
        Demo{ "Render to texture", Demo_RTT },
        Demo{ "Scene graph inspector", Demo_SceneGraphInspector },
        Demo{ "Screenshot", Demo_Screenshot },
        Demo{ "Serialization", Demo_Serialization },
        Demo{ "Sky", Demo_Environment },
        Demo{ "Synchronization", Demo_Synchro },
        Demo{ "Window HUD", Demo_WindowHUD },
    } },
    Demo{ "Stats", Demo_Stats },
    Demo{ "About", Demo_About }
};

struct MainGUI : public vsg::Inherit<ImGuiContextNode, MainGUI>
{
    Application& app;
    MainGUI(Application& app_) : app(app_) { }
    mutable ImVec2 asize;
    mutable std::optional<std::string> attribution;

    void render(ImGuiContext* imguiContext) const override
    {
        ImGui::SetCurrentContext(imguiContext);
        ImGui::Begin("Welcome to Rocky");
        for (auto& demo : demos)
            render(demo);
        ImGui::End();
        renderAttribution();
    }

    void render(const Demo& demo) const
    {
        if (ImGui::CollapsingHeader(demo.name.c_str()))
        {
            if (demo.function)
                demo.function(app);
    
            if (!demo.children.empty())
            {
                ImGui::Indent();
                for (auto& child : demo.children)
                    render(child);
                ImGui::Unindent();
            }
        }
    }

    void renderAttribution() const
    {
        // Map attribution
        if (!attribution.has_value())
        {
            std::string buf;
            app.mapNode->map->each([&](auto layer)
                {
                    if (layer->status().ok() && layer->attribution.has_value()) {
                        if (!buf.empty())
                            buf += " | ";
                        buf += layer->attribution->text;
                    }
                });
            attribution = buf;
        }

        if (!attribution->empty())
        {
            auto winsize = ImGui::GetIO().DisplaySize;
            ImGui::SetNextWindowPos(ImVec2(winsize.x - asize.x, winsize.y - asize.y));
            ImGui::SetNextWindowBgAlpha(0.65f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
            ImGui::Begin("##Attribution", nullptr,
                ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | 
                ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove);
            ImGui::TextUnformatted(attribution->c_str());
            asize = ImGui::GetWindowSize();
            ImGui::End();
            ImGui::PopStyleVar(1);
        }
    }
};


int main(int argc, char** argv)
try
{
    vsg::CommandLine args(&argc, argv);
    auto traits = vsg::WindowTraits::create(10, 10, 1920, 1080, "Main Window");
    if (std::find(argv + 1, argv + argc, std::string_view("--help")) != argv + argc)
    {
        // Application prints the shared options and exits when it sees --help.
        std::cout << "rocky_demo options\n"
                  << "    --screen N    Start on VSG screen N (zero-based). Overrides ROCKY_SCREEN.\n";
    }
    else
    {
        std::string argument;
        const bool hasScreenArg = args.read("--screen", argument) || args.read("--screen");
        const char* setting = hasScreenArg ? argument.c_str() : std::getenv("ROCKY_SCREEN");
        if (setting)
        {
            std::string_view value(setting);
            const char* end = value.data() + value.size();
            auto result = std::from_chars(value.data(), end, traits->screenNum);
            if (result.ec != std::errc{} || result.ptr != end || traits->screenNum < 0)
            {
                Log()->error("{} requires a non-negative screen index, for example 0 or 1.",
                    hasScreenArg ? "--screen" : "ROCKY_SCREEN");
                return 1;
            }
        }
    }

    const bool openfreemap = args.read("--openfreemap");
    std::string vectorStyle = "openfreemap-terrain.style.json";
    args.read("--vector-style", vectorStyle);

    // instantiate the application engine.
    rocky::Application app(argc, argv);

    // Exit if the user tries to load a file and failed:
    if (app.commandLineStatus.failed())
    {
        Log()->error(app.commandLineStatus.error().string());
        exit(-1);
    }

    // Add some default layers if the user didn't load a file:
    auto map = app.mapNode->map;

    // This configures an ordinary map layer; terrain paging and view styling live entirely in Rocky.
    if (openfreemap)
    {
        auto vectors = StyledFeatureLayer::create();
        vectors->name = "OpenFreeMap terrain vectors";
        vectors->attribution = { "OpenFreeMap | OpenMapTiles | (c) OpenStreetMap contributors", "https://openfreemap.org" };
        auto found = vsg::findFile(vectorStyle, app.vsgcontext->searchPaths);
        vectors->styleURI = URI(found.empty() ? vectorStyle : found.string());
        vectors->maxDataLevel = 14u;
        auto opened = vectors->open(app.io());
        if (opened.failed()) { Log()->error(opened.error().message); return 1; }
        map->add(vectors);
        app.mapNode->terrainSettings().maxLevel = 18u;
        Log()->info("OpenFreeMap attribution: {}", vectors->attributionText());
    }

    if (map->layers().empty())
    {
        auto imagery = rocky::TMSImageLayer::create();
        imagery->uri = "https://readymap.org/readymap/tiles/1.0.0/7/";
        imagery->attribution = { "ReadyMap(R) data courtesy of Pelican Mapping", "https://readymap.org" };
        map->add(imagery);

        auto elevation = rocky::TMSElevationLayer::create();
        elevation->uri = "https://readymap.org/readymap/tiles/1.0.0/116/";
        map->add(elevation);
    }

    // Create the main window:
    auto& window = app.display.addWindow(traits);
    if (!window)
        return 1;

    if (openfreemap)
    {
        Viewpoint vp;
        vp.point = GeoPoint(SRS::WGS84, -77.0365, 38.8985);
        vp.range = Distance(4.0, Units::KILOMETERS);
        MapManipulator::get(window.view(0).vsgView)->setViewpoint(vp, std::chrono::duration<float>(0));
    }

    // Attach our GUI in the main view:
    auto imguiRenderer = ImGuiRenderer::create(window.vsgWindow);
    app.install(imguiRenderer, window.view(0).vsgView);
    auto mainGUI = MainGUI::create(app);
    imguiRenderer->add(mainGUI);

    // Application-owned final HUD; declared after app so its resources are detached before app shuts down.
    WindowImGuiHUD windowHUD(app, window, [mainGUI](ImGuiContext* context, const ImVec2& mouse)
        {
            drawWindowHUD(context, mouse, mainGUI->asize.y);
        });
    app.viewer->setObject("demo.window-hud", windowHUD.state());

    // Add a general purpose handler for mouse events:
    auto geomouse = GeoMouseHandler::create(app);
    app.viewer->getEventHandlers().emplace_back(geomouse);
    app.viewer->setObject("demo.mouse", geomouse);

    // Add a light if we need one
    if (!app.display.window(0).view(0).find<SkyNode>())
        app.scene->addChild(vsg::createHeadlight());

    // run until the user quits.
    return app.run();
}
catch (const vsg::Exception& e)
{
    Log()->error("{}", e.what());
    return 1;
}
