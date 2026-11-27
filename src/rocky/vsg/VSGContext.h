/**
 * rocky c++
 * Copyright 2026 Pelican Mapping
 * MIT License
 */
#pragma once
#include <rocky/vsg/Common.h>
#include <rocky/vsg/Polyfill.h>
#include <rocky/vsg/SharedRenderData.h>
#include <rocky/vsg/VSGUtils.h>
#include <rocky/Context.h>
#include <rocky/Callbacks.h>
#include <rocky/Rendering.h>
#include <vsg/all.h>
#include <deque>
#include <vector>
#include <shared_mutex>

namespace ROCKY_NAMESPACE
{
    class MapNode;

    class VSGContextImpl;
    using VSGContext = VSGContextImpl*;

    // NB: This value is currently hard-coded in VSG (as of 1.1.14)
    constexpr std::uint32_t VSG_SHADOW_CAMERA_TRAVERSAL_MASK = 0x01;

    namespace detail
    {
        using GuiRecorder = std::function<void(const RenderingState&, void* guiContext)>;
        using GuiRecorders = std::deque<GuiRecorder>;
    }

    /**
     * Rocky runtime context to use with a VSG-based application.
     * Use VSGContextFactory::create to VSGContext instance.
     */
    class ROCKY_EXPORT VSGContextImpl : public ContextImpl, public ObjectLifecycle
    {
    public:
        //! VSG viewer
        inline const vsg::ref_ptr<vsg::Viewer>& viewer() const;

        //! Creates and weakly tracks a view, including views used for offscreen rendering.
        //! Thread-safe; returns null if VSG assigns an ID outside Rocky's per-view storage.
        vsg::ref_ptr<vsg::View> createView(vsg::ref_ptr<vsg::Camera> camera = {}, vsg::ref_ptr<vsg::Node> scene = {});

        //! Weakly tracks an externally created view. Repeated registration is harmless.
        //! Thread-safe; returns false for null views or unsupported IDs, without retaining the view.
        bool trackView(vsg::View* view);

        //! Counts distinct live tracked IDs, including internal views and pending additions.
        //! Thread-safe; a slot remains in use until the last owner releases its view.
        std::size_t numViewsInUse() const;

        //! VSG object sharing
        vsg::ref_ptr<vsg::SharedObjects> sharedObjects;

        //! VSG readerwriter options
        vsg::ref_ptr<vsg::Options> readerWriterOptions;

        //! Search paths for vsg::findFile
        vsg::Paths searchPaths;

        //! Number of render-on-demaframe rendered requests
        std::atomic_int renderRequests = { 0 };

        //! Request a frame render. Thread-safe.
        void requestFrame();

        //! Whether rendering is enabled in the current frame.
        bool renderingEnabled = true;

        //! Startup request for the opt-in vector pass; each view resolves its own eligibility and fallback.
        bool slugPassRequested = false;

        //! Capability enabled while creating the shared device; unknown external devices retain fallback.
        bool slugPassStorageIndexing = false;

        //! Requested samples for new DisplayManager windows; zero preserves the caller's traits.
        //! Set before creating windows. VSG selects the supported count for each render pass.
        VkSampleCountFlags msaaSamples = 0;

        //! Shared shader compile settings. Use this to insert shader defines
        //! that should be used throughout the application; things like enabling
        //! lighting, debug visuals, etc.
        vsg::ref_ptr<vsg::ShaderCompileSettings> shaderCompileSettings;

        //! Custom vsg object disposer (optional)
        //! By default Runtime uses its own round-robin object disposer
        std::function<void(vsg::ref_ptr<vsg::Object>)> disposer;

        //! Active display view IDs for main-view rendering/compute; excludes internal offscreen views.
        std::vector<std::uint32_t> activeViewIDs = { 0 };

        //! Callback fired during each update pass.
        Callback<VSGContext> onUpdate;

        //! Callbacks to render GUI elements
        detail::GuiRecorders guiRecorders;

        //! Polyfill Vulkan Extension functions (not supplied by VSG yet)
        VulkanExtensions* ext();

        //! User-provided function that will return a device pixel ratio
        //! (this is usually platform-specific)
        std::function<float()> devicePixelRatio = []() { return 1.0f; };

        //! Shared rendering data (usually internal)
        std::shared_ptr<SharedRenderData> sharedRenderData;

    public:

        //! Queue a function to run during the update pass.
        //! This is a safe way to do things that require modifying the scene
        //! or compiling vulkan objects
        void onNextUpdate(std::function<void(VSGContext)> function);

        //! Compiles the Vulkan primitives for an object. This is a thread-safe
        //! operation. Each call to compile() might block the viewer to access
        //! a compile manager, so it is always a good idea to batch together as
        //! many compile operations as possible (e.g., with vsg::Objects) for good
        //! performance.
        //! @return the compile result, which you should use to check for errors.
        vsg::CompileResult compile(vsg::ref_ptr<vsg::Object> object) override;

        //! Destroys a VSG object, eventually. 
        //! Call this to get rid of descriptor sets you plan to replace.
        //! You can't just let them go since they recycle internally and 
        //! you could end up trying to destroy a vulkan object while
        //! compiling new objects, which will result in a validation error
        //! and leaked memory.
        //! https://github.com/vsg-dev/VulkanSceneGraph/discussions/949
        void dispose(vsg::ref_ptr<vsg::Object> object) override;

        //! Queues a bufferinfo list for transfer to the GPU. This is an alternative
        //! to marking the buffer as DYNAMIC_DATA and marking it dirty(), which
        //! is inefficient for large numbers of buffers whose data is only
        //! updated periodically.
        void upload(const vsg::BufferInfoList& bufferInfos, bool now = false);
        void upload(const vsg::ImageInfoList& imageInfos, bool now = false);

        //! The VSG/Vulkan device shared by all displays
        vsg::ref_ptr<vsg::Device> device();

        //! Call this once per frame to execute pending tasks, integrate compile results,
        //! and fire onUpdate callbacks.
        void update();

        //! Queue an operation to run during a future update pass.
        //! Only one queued operation will run per frame, the highest priority one
        //! running first.
        void scheduleMeteredUpdate(vsg::Operation* operation, std::function<float()> getPriority = {});

        //! Utility to compile a new rendergraph before adding it to a scene.
        void compileRenderGraph(vsg::ref_ptr<vsg::RenderGraph> renderGraph, vsg::ref_ptr<vsg::Window> window);

        //! Removes compiler references before destroying a display view and its owned shadow views.
        //! Call on the update thread while the view is alive. Waits for compilation; returns false on failure.
        bool removeViewCompileContexts(vsg::View* view);

        //! Utility to safely recompile a descriptor set.
        void recompileDescriptorSet(vsg::ref_ptr<vsg::DescriptorSet> descriptorSet);

        void addViewDependentStateToShaderSet(vsg::ShaderSet* shaderSet, VkShaderStageFlags stageFlags);

        void enableViewDependentStateUniforms(vsg::GraphicsPipelineConfigurator* gpc);

        //! Destructor
        virtual ~VSGContextImpl();

    private:
        vsg::ref_ptr<vsg::Viewer> _viewer;

        mutable std::mutex _viewsMutex;
        std::vector<vsg::observer_ptr<vsg::View>> _viewsInUse;

        mutable std::shared_mutex _viewCompileMutex;
        mutable std::mutex _compileMutex;
        mutable std::mutex _compileTraversalMutex; // guards access to VSG's (not thread-safe) CompileManager
        vsg::CompileResult _compileResult;

        // deferred deletion container (garbage collector)
        mutable std::mutex _gc_mutex;
        std::deque<std::vector<vsg::ref_ptr<vsg::Object>>> _gc;

        vsg::ref_ptr<vsg::CommandGraph> _computeCommandGraph;

        vsg::ref_ptr<VulkanExtensions> _vulkanExtensions;

        // dispatcher for all update operations
        vsg::ref_ptr<vsg::Operation> _updateOperation;

        // priority queue for one-shot priority tasks
        vsg::ref_ptr<vsg::Operation> _priorityUpdateQueue;

        // one-shot update function queue
        std::mutex _functionsToRunDuringNextUpdateMutex;
        std::vector<std::function<void(VSGContext)>> _functionsToRunDuringNextUpdate;

    private:
        //! Construct a new VSG-based application instance
        VSGContextImpl(vsg::ref_ptr<vsg::Viewer> viewer);

        //! Construct a new VSG-based instance with the given cmdline args
        VSGContextImpl(vsg::ref_ptr<vsg::Viewer> viewer, int& argc, char** argv);

        //! Disable copy/move constructors
        VSGContextImpl(const VSGContextImpl& rhs) = delete;
        VSGContextImpl(VSGContextImpl&& rhs) noexcept = delete;

        void ctor(int& argc, char** argv);

        friend class Application;
        friend class VSGContextFactory;
        friend class MapNode;
    };

    inline const vsg::ref_ptr<vsg::Viewer>& VSGContextImpl::viewer() const {
        return _viewer;
    }

    class VSGContextSingleton
    {
    public:
        VSGContextSingleton() = default;
        VSGContextSingleton(VSGContextImpl* ptr) : _unique(ptr) {}
        inline VSGContext get() { return _unique.get(); }
        inline const VSGContext get() const { return _unique.get(); }
    private:
        std::unique_ptr<VSGContextImpl> _unique;
    };

    /**
    * Factory singleton for creating a VSGContext instance.
    */
    class VSGContextFactory
    {
    public:
        template<typename... Args>
        static VSGContextSingleton create(Args&&... args) {
            return VSGContextSingleton(new VSGContextImpl(std::forward<Args>(args)...));
        }
    };
}
