<h1>:mountain: Rocky</h1>

Rocky is a C++ SDK for rendering maps and globes. <img align="right" width="200" alt="Screenshot 2023-02-22 124318" src="https://user-images.githubusercontent.com/326618/220712284-8a17d87a-431f-4966-a425-0f2628b23b40.png">

Rocky will render an accurate 3D or 2D map with real geospatial imagery and elevation data. It supports thousands of map projections and many popular geodata sources including GeoTIFF, TMS, OpenStreetMap, WMTS, WMS, and Azure Maps. Rocky's data model is inspired by the osgEarth SDK, a 3D GIS toolkit created in 2008 and still in wide use today.

![Windows](https://github.com/pelicanmapping/rocky/actions/workflows/ci-windows-minimal.yml/badge.svg)
![Linux](https://github.com/pelicanmapping/rocky/actions/workflows/ci-linux-minimal.yml/badge.svg)

[Rocky 1.2 release notes (unreleased)](docs/releases/1.2.md)

<!-- TOC start (generated with https://github.com/derlin/bitdowntoc) -->

- [Setup](#setup)
   * [Build the SDK](#build-the-sdk)
   * [Run the Demo](#run-the-demo)
- [Hello World](#hello-world)
   * [main.cpp](#maincpp)
   * [CMakeLists.txt](#cmakeliststxt)
- [Maps](#maps)
   * [Imagery](#imagery)
   * [Terrain Elevation](#terrain-elevation)
   * [Elevation Queries](#elevation-queries)
   * [Vector Features](#vector-features)
   * [Spatial Reference Systems](#spatial-reference-systems)
- [Annotations](#annotations)
   * [Creating entities and components](#creating-entities-and-components)
   * [The entity registry](#the-registry)
   * [Control components](#control-components)
- [Integrations](#integrations)
   * [Rocky and ImGui](#rocky-and-dear-imgui)
   * [Rocky and VulkanSceneGraph](#rocky-and-vulkanscenegraph)
   * [Rocky and Qt](#rocky-and-qt)
- [Acknowledgements](#acknowledgements)

<!-- TOC end -->

<hr/>
<img width="100%" alt="image" src="https://github.com/user-attachments/assets/3767d7e8-364c-498f-a09f-2b0e17b45c0a">


<br/><br/>
# Setup

## Build the SDK
Rocky builds on Windows and Linux with CMake 3.21 or newer. Applications use C++17. The default build also needs a
C++20-capable compiler for the optional Slughorn adapter. The renderer requires VulkanSceneGraph 1.1.12 or newer, Vulkan headers
1.3.261 or newer, and a Vulkan loader. Install the Vulkan SDK and a vcpkg checkout before running the Windows bootstrap.

From a Windows command prompt in the repository root, set `VCPKG_DIR` to your vcpkg checkout and run:

```bat
bootstrap-vcpkg.bat
build\build.bat
```

The bootstrap configures the project in `..\build`. The second command builds RelWithDebInfo and installs the SDK and
demos in `..\install`. If you selected a different build directory during bootstrap, set `BUILD_DIR` before building.

On Linux, set `VCPKG_DIR` and run these commands from the repository root:

```sh
bash bootstrap-vcpkg.sh -S . -B ../build
cmake --build ../build --parallel
cmake --install ../build --prefix ../install
```

You can also supply the dependencies through your package manager. See [Acknowledgements](#acknowledgements).
Dear ImGui 1.92 or newer enables dynamic fonts.

## Run the Demo

For a default Windows bootstrap, run the following from the repository root. Substitute your build and install
directories if you customized them. On Linux, launch `../install/bin/rocky_demo`.

```bat
set "PATH=%CD%\..\install\bin;%CD%\..\build\vcpkg_installed\x64-windows-release\bin;%PATH%"
set "ROCKY_FILE_PATH=%CD%\..\install\share\rocky"
set "PROJ_DATA=%CD%\..\build\vcpkg_installed\x64-windows-release\share\proj"
```

Vertical datum conversions require the grid for the datum you use. For EGM96, run:

```bat
..\build\vcpkg_installed\x64-windows-release\tools\proj\projsync --target-dir "%PROJ_DATA%" --file us_nga_egm96_15.tif
```

Launch the demo:
```
rocky_demo
```
<img width="500" alt="Screenshot 2023-02-22 124318" src="https://user-images.githubusercontent.com/326618/236200807-73567789-a5a3-46d5-a98d-e9c1f24a0f62.png">

There are some JSON map files in the `data` folder. Load one with the `--map` option:
```
rocky_demo --map data\openstreetmap.map.json
```
<img width="500" alt="Screenshot 2023-02-22 124318" src="https://github.com/user-attachments/assets/9590cca6-a170-4418-8588-1ee1d2b72924">


<br/><br/>
# Hello World

The easiest way to write a turnkey Rocky app is to use the `rocky::Application` object. It will create a viewer, a default map, and a scene graph to store everything you want to visualize.

## main.cpp
```c++
#include <rocky/rocky.h>

int main(int argc, char** argv)
{
    rocky::Application app(argc, argv);

    auto imagery = rocky::TMSImageLayer::create();
    imagery->uri = "https://readymap.org/readymap/tiles/1.0.0/7/";
    app.mapNode->map->add(imagery);

    return app.run();
}
```

## CMakeLists.txt
```cmake
cmake_minimum_required(VERSION 3.21)
project(myApp VERSION 0.1.0 LANGUAGES CXX C)
find_package(rocky CONFIG REQUIRED)
add_executable(myApp main.cpp)
target_link_libraries(myApp PRIVATE rocky::rocky)
install(TARGETS myApp RUNTIME DESTINATION bin)
```

<br/><br/>
# Maps
To render a map the first thing we need is map data. Map data can be huge and usually will not fit into the application's memory all at once. To solve that problem the standard approach is to process the source data into a hierarchy of *map tiles* called a *tile pyramid*.

Rocky supports a number of different map data *layers* that will read either *tile pyramids* from the network, or straight raster data from your local disk.

## Imagery
*Image layers* display the visible colors of the map. It might be satellite or aerial imagery, or it might be a rasterized cartographic map. Here are some ways to load image layers into Rocky.

### Loading Imagery from the Network
Let's start with a simple TMS ([OSGeo Tile Map Service](https://wiki.osgeo.org/wiki/Tile_Map_Service_Specification)) layer:
```c++
#include <rocky/rocky.h>
using namespace rocky;
...

// The map data model lives in our Application object.
Application app;
auto& map = app.mapNode->map;
...

// A TMS layer can use the popular TMS specification:
auto tms = TMSImageLayer::create();
tms->uri = "https://readymap.org/readymap/tiles/1.0.0/7";

map->add(tms);
```

We can also use the `TMSImageLayer` to load generic "XYZ" tile pyramids from the network. In this example, we are loading OpenStreetMap data.
```c++
// This will load the rasterized OpenStreetMap data.
// We comply with the TOS by including attribution too.
auto osm = TMSImageLayer::create();
osm->uri = "https://tile.openstreetmap.org/{z}/{x}/{y}.png";
osm->attribution = rocky::Hyperlink{ "\u00a9 OpenStreetMap contributors", "https://openstreetmap.org/copyright" };

// This data source doesn't report any metadata, so we need to tell Rocky
// about its tiling profile. Most online data sources use "spherical-mercator".
osm->profile = rocky::Profile("spherical-mercator");

map->add(osm);
```

### Loading a Local File
You can load imagery datasets from your local disk as well. To do so we will use the `GDALImageLayer`. This layer is based on the [GDAL](https://gdal.org/en/stable/) toolkit which supports a vast array of raster formats.
```c++
auto local = GDALImageLayer::create();
local->uri = "data/imagery/world.tif"; // a local GeoTIFF file

map->add(local);
```
You can add as many image layers as you want - Rocky will composite them together at runtime.

## Terrain Elevation
Terrain elevation adds 3D heightmap data to your map.

Rocky supports elevation grid data in three formats:
* Single-channel TIFF (32-bit float)
* Mapbox-encoded PNG
* Terrarium-encoded PNG

```c++
auto elevation = TMSElevationLayer::create();
elevation->uri = "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/{z}/{x}/{y}.png";
elevation->profile = Profile("spherical-mercator");
elevation->encoding = ElevationLayer::Encoding::TerrariumRGB;
map->add(elevation);
```

## Elevation Queries
It is often useful to query the elevation at a given location. There are two ways to do it.

### Intersect the scene graph
This method is fast, but it is limited to whatever terrain triangles are currently
in memory. Thus the result will depend on where your camera is and how much data is loaded.
```c++
GeoPoint point(SRS::WGS84, longitude, latitude);

auto hit = mapNode->terrainNode->intersectVertical(point);

if (hit.ok())
    double elevation = hit->point.transform(SRS::WGS84).z;
```

### Query the source data
This method is the most accurate, and does not depend on what data is currently
loaded in the scene since it goes straight to the source layer. But it's usually slower.
```c++
ElevationSampler sampler;
sampler.layer = elevationLayerFromMap;

Result<ElevationSample> result = sampler.sample(point, app.io());

if (result.ok())
    Log()->info("Result = {}m", result->height);

// or, return a clamped GeoPoint:
Result<GeoPoint> clampedPoint = sampler.clamp(point, app.io());
```

You can also batch queries to the `ElevationSampler`, which speeds things up when querying a localized area. A batched query session modifies the input data directly. It expects the `SRS` of the points you plan to sample. You also get optional control over the sampling resolution ... lower resolution is often faster.
```c++
ElevationSampler sampler;
sampler.layer = ...;

auto session = sampler.session(app.io());
session.srs = pointsSRS; // required!
session.resolution = Distance(100, Units::METERS);
session.clampRange(points.begin(), points.end());
```
We use this technique in the `Demo_MVTFeatures.h` example to clamp GIS features to the terrain.

<br/>

## Vector Features
Rocky reads GIS features through GDAL, including Shapefile, GeoPackage, and FlatGeobuf datasets.

Open an ESRI Shapefile and iterate over all its features:
```c++
#include <rocky/GDALFeatureSource.h>
...
auto fs = rocky::GDALFeatureSource::create();
fs->uri = "my_vectors.shp";
auto status = fs->open();

if (status.ok())
{
    fs->each(app.io(), [](Feature&& feature)
        {
            // ... each Feature object contains geometry and fields
        });
}
```

Use `FeatureBuilder` to turn line features into ECS geometry:

```c++
std::vector<Feature> features;
fs->each(app.io(), [&](Feature&& feature)
{
    feature.geometry.convertToType(Geometry::Type::LineString);
    features.emplace_back(std::move(feature));
});

LineStyle style;
LineGeometry geometry;
FeatureBuilder builder;
builder.buildLineGeometry(features, style, geometry);

app.registry.write([&](entt::registry& registry)
{
    auto entity = registry.create();
    auto& lineStyle = registry.emplace<LineStyle>(entity, style);
    auto& lineGeometry = registry.emplace<LineGeometry>(entity, std::move(geometry));
    registry.emplace<Line>(entity, lineGeometry, lineStyle);
});
```

For a terrain map with styled fills and lines, use a `StyledFeature` layer. The first example reads local GDAL features.
The second streams OpenFreeMap vector tiles and enables a persistent URI cache. Both require GDAL and Slughorn.

```sh
rocky_demo --map data/styled-features.map.json
rocky_demo --map data/openfreemap.map.json --cache rocky-cache
```

The cache directory is relative to the working directory. It stores successful URI reads across runs and has no automatic
expiry or disk-size limit. Requests with custom headers bypass the shared response cache.
See the [local style and source binding](data/styled-features.map.json), the [OpenFreeMap style](data/openfreemap-terrain.style.json),
and the [MVT feature demo](src/apps/rocky_demo/Demo_MVTFeatures.h).

<br/>

# Spatial Reference Systems

A **Spatial Reference System (SRS)** defines how geographic data is mapped to real-world locations. It specifies the coordinate system, projection, and datum used to interpret spatial data. SRSs are essential for ensuring that geographic features are accurately located and can be combined or compared across different datasets.

In Rocky, the `SRS` class (see `SRS.h`) provides a convenient interface for working with spatial reference systems. It allows you to define, query, and convert between different coordinate systems, such as geographic (latitude/longitude) and projected (e.g., UTM, Web Mercator).

### Built-in SRS Definitions

Rocky provides several commonly used SRS definitions as static constants in `SRS.h`, so you don't need to remember EPSG codes or WKT strings. These include:

- `rocky::SRS::WGS84` &mdash; Geographic coordinates (latitude/longitude, EPSG:4326)
- `rocky::SRS::SPHERICAL_MERCATOR` &mdash; Spherical Mercator (meters, EPSG:3857)
- `rocky::SRS::ECEF` &mdash; Earth Centered Earth Fixed (meters, geocentric)

You can use these directly in your code:
```c++
#include <rocky/SRS.h>

// Use the built-in WGS84 SRS
auto srs_geographic = rocky::SRS::WGS84;
```

### Creating and Using an SRS

You can also create an SRS from an EPSG code, WKT string, or PROJ init string:
```c++
rocky::SRS srs_custom("EPSG:32633"); // UTM zone 33N
```

**Checking SRS Properties:**
```c++
if (srs_geographic.isGeodetic()) {
    // This SRS uses latitude/longitude coordinates
}
```

**Transforming Coordinates:**
```c++
rocky::GeoPoint geo_point(srs_geographic, 12.0, 55.0, 0.0); // lon, lat, alt
auto utm_point = geo_point.transform(srs_custom);
```

Spatial reference systems ensure that your map data aligns correctly, support accurate distance and area calculations, and enable visualization in a wide variety of map projections. For more details, refer to the documentation in `SRS.h` and the examples provided in the Rocky source code.

<br/><br/>

# Annotations

*This subsystem is completely optional. Since Rocky is built with [VulkanSceneGraph](https://github.com/vsg-dev/VulkanSceneGraph), you can use its API to populate your scene in any way you choose. Rocky also provides some [helper objects](#rocky-and-vulkanscenegraph) for integrating with VSG.*

Rocky has a set of built-in primitives for displaying objects on the map.

* Polygon - a collection of 2D closed rings with optional holes
* Line - a string of 2D line segments
* Point - a collection of points
* Mesh - a collection of 3D triangles
* Model - a 3D model
* Widget - an interactive UI panel (for labels, icons, or custom UIs)
* Label - a simple text label (based on Widget)
* Decal - an image projected on the terrain or other geometry

To create and manage these elements, Rocky uses an [Entity Component System](https://en.wikipedia.org/wiki/Entity_component_system) (ECS) driven by the popular [EnTT](https://github.com/skypjack/entt) SDK. We will not delve into the benefits of an ECS for data management here. Suffice it to say that it is a very popular mechanism used in modern gaming and graphics engine with excellent performance and scalability benefits.

## Creating Entities and Components
Call `app.realize()` before creating entities so the component systems can initialize.
```c++
#include <rocky/rocky.h>

using namespace rocky;

Application app;
...

// Add a label to the application registry at a fixed geographic position.
void addLabel(const std::string& text)
{
    // Start by acquiring a write-lock on the registry.
    // The lock will release automatically at the end of the current scope.
    auto [lock, registry] = app.registry.write();

    // create a new entity
    auto entity = registry.create();
    
    // attach a simple label:
    registry.emplace<Label>(entity, text);
    
    // attach a Transform component to position our entity on the map:
    Transform& transform = registry.emplace<Transform>(entity);
    transform.position = GeoPoint(SRS::WGS84, -76, 34, 0);
    transform.dirty(registry);
}
```
As you can see, the ECS works by creating an `entity` and then attaching *components* to that entity. You are not limited to Rocky's built-in components; you can create and attach your own types as well.

## The Registry
Let's briefly talk about the *Entity Registry*. In the ECS, the *registry* is a database that holds all your entities and components. Rocky wraps the EnTT `entt::registry` in a locking mechanism that makes it safer to access your registry from more than one thread should you choose to do so. You just need to follow this usage pattern:
```c++
auto [lock, registry] = app.registry.write();
auto entity = registry.create();
registry.emplace<Transform>(entity);
```

Use a read lock to inspect existing components. The lock lasts until the wrapper goes out of scope. This
example assumes `entity` already has a `Transform`:

```c++
auto reader = app.registry.read();
auto position = reader->get<Transform>(entity).position;
```

The lambda overload scopes the lock to the callback. Take a write lock when changing a component that another thread
might also access:

```c++
app.registry.write([&](entt::registry& registry)
{
    auto& transform = registry.get<Transform>(entity);
    transform.position = GeoPoint(SRS::WGS84, -72, 34, 0);
    transform.dirty(registry);
});
```

While the example here will show you the basics, we recommend you read up on the [EnTT SDK](https://github.com/skypjack/entt) if you want to understand the full breadth of the registry's API!

## Control Components
*Control Components* do not render anything, but rather affect how other components attached to your entity behave.

### Transform
As we've already seen, you can position an entity using a `Transform` component:
```c++
// Use a 'write' block to emplace the Transform.
// Later you can use a 'read' block to update it.
app.registry.write([&](entt::registry& registry)
    {
        Transform& transform = registry.emplace<Transform>(entity);

        // Set the geospatial position in the SRS of your choice:
        transform.position = GeoPoint(SRS::WGS84, -76, 34, 0);

        // Whether any geometry (like a Line or Model) attached to the same entity
        // will render relative to a topographic tangent plane
        transform.topocentric = true;
    });
```

### TerrainAnchor

Pair `TerrainAnchor` with a `Transform` to keep an entity at the loaded terrain height without changing its horizontal
location. Use `offset` to position it above the surface, in meters.

```c++
app.registry.write([&](entt::registry& r)
    {
        auto& xform = r.emplace<Transform>(entity);
        xform.position = GeoPoint(SRS::WGS84, -76, 34, 0);

        auto& anchor = r.emplace<TerrainAnchor>(entity);
        anchor.offset = 10.0; // meters above the terrain
    });
```

### Visibility
Use the `Visibility` component to toggle an entity's visibility. (Rocky automatically adds a `Visibility` whenever you create one of the built-in primitive types - you don't have to emplace it yourself.) The component is actually an array so you can control visibility on a per-view basis.
```c++
// Set visibility on a particular view:
app.registry.read([&](entt::registry& r)
    {
        Visibility& vis = r.get<Visibility>(entity);
        vis.visible[0] = true; // index 0 is the default view
    });

// Or set it across all views using the setVisible convenience function:
app.registry.read([&](entt::registry& r)
    {
        rocky::setVisible(r, entity, true);
    });
```

### PixelScale
Mainly for use with 3D models (i.e. the `NodeGraph` component), `PixelScale` will automatically scale an object such that it takes up a certain size (in pixels) on screen. You should always pair a `PixelScale` component with a `Transform` component. This example scales your object to stay between 32 and 256 pixels in size (approximately!)
```c++
app.registry.write([&](entt::registry& r)
    {
        auto& model = r.emplace<NodeGraph>(entity);
        model.node = myModelNode;

        auto& xform = r.emplace<Transform>(entity);
        xform.position = GeoPoint(SRS::WGS84, -76, 34, 0);

        auto& pixelScale = r.emplace<PixelScale>(entity);
        pixelScale.minPixels = 32.0f;
        pixelScale.maxPixels = 256.0f;
    });
```

### Overlay
Attach `Overlay` to an entity with a `Polygon`, `Line`, `Point`, or `Mesh` component to drape its geometry on the terrain.
Use the default `OverlayMode::Vector` for resolution-independent rendering, or `OverlayMode::Raster` to render at a
fixed image resolution.

```c++
app.registry.write([&](entt::registry& r)
    {
        // The entity already has a Polygon, Line, Point, or Mesh component.
        auto& overlay = r.emplace<Overlay>(entity);
        overlay.mode = OverlayMode::Vector; // default; or OverlayMode::Raster
        overlay.color.a = 0.8f; // overlay opacity
        overlay.resolution = { 1024u, 1024u }; // used by Raster mode and raster fallback
    });
```

Georeferenced geometry is positioned automatically. For local geometry, pair the entity with a `Transform` to set its
position and scale. Prefer `Polygon` for filled areas with boundaries and holes.

Other control components include:
* `ActiveState` (for the overall active state of an entity)
* `Declutter` (whether, and how, the entity participates in screen decluttering)

In the `rocky_demo` application you will find example code for each component, in the header files `Demo_Icon.h`, `Demo_Line.h`, etc.



<hr/>
<img width="100%" alt="image" src="https://github.com/user-attachments/assets/96f128d5-9391-4b92-aa00-6b9fde0a2b35">


<br/><br/>

# Integrations

# Rocky and Dear ImGui

[Dear ImGui](https://github.com/ocornut/imgui) is a runtime UI SDK for C++. Rocky integrates with ImGui in two ways.

### ImGui Widgets
Rocky has an ECS component called `Widget` that lets you place an ImGui window anywhere on the Map (using a `Transform`) and treat it just like other components.

```c++
auto [lock, registry] = app.registry.write();

auto entity = registry.create();

Widget& widget = registry.emplace<Widget>(entity);

widget.render = [](WidgetInstance& i)
{
    ImGui::SetCurrentContext(i.context);
    ImGui::SetNextWindowPos(i.position, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin(i.uid.c_str(), nullptr, i.windowFlags))
    {
        i.checkFocus();
        ImGui::TextUnformatted("Hello, world!");
    }
    ImGui::End();
};

auto& transform = registry.emplace<Transform>(entity);
transform.position = GeoPoint(SRS::WGS84, 0, 0);
```

Rendering images or icons with ImGui is easy too. Use the `rocky::ImGuiImage` class to wrap a Rocky `Image` for use with ImGui:
```c++
rocky::Image::Ptr image;
...
ImGuiImage imguiImage(image, vsgcontext);
...
// later, to render...
ImGui::Image(imguiImage.handle(), imguiImage.size());
```

**IMPORTANT!!** Anything you do with ImGui-based Widgets is *context-sensitive* so you must activate the current context explicitly when rendering by calling
```c++
ImGui::SetCurrentContext(...);
```

[Demo_Widget.h](src/apps/rocky_demo/Demo_Widget.h) and [Demo_LabelFeatures](src/apps/rocky_demo/Demo_LabelFeatures.h) and [Demo_Simulation](src/apps/rocky_demo/Demo_Simulation.h) have more examples.

### Creating an Application GUI
Rocky has an `ImGuiIntegration` API that makes it easy to render a GUI atop your map display.
```c++
#include <rocky/rocky_imgui.h>
...

struct MyGUI : public vsg::Inherit<ImGuiContextNode, MyGUI>
{
    void render(ImGuiContext* imguiContext) const override
    {
        ImGui::SetCurrentContext(imguiContext); // important!!
        
        if (ImGui::Begin("Main Window")) 
        {
            ImGui::Text("Hello, world!");
        }
        ImGui::End();
    }
};
...

Application app;
...

auto traits = vsg::WindowTraits::create(1920, 1080, "Main Window");
auto& window = app.display.addWindow(traits);

auto imguiRenderer = ImGuiRenderer::create(window.vsgWindow);
imguiRenderer->add(MyGUI::create());
app.install(imguiRenderer, window.view(0).vsgView);
```
That's it. **Don't forget** to call `ImGui::SetCurrentContext` at the top of your `render` function!



<br/><br/>

# Rocky and VulkanSceneGraph
Rocky provides several helpers and techniques for working with the VulkanSceneGraph renderer.

## Objects

### MapNode
A `MapNode` renders the contents of a `Map`. In classic *Model-View-Controller* parlance, `MapNode` is the *View* and `Map` is the *Model*.

Each `MapNode` contains a single `Map` that it will render. You can have multiple `MapNode` objects in your scene graph. They can share `Map` objects if you like.

Besides the `Map` itself, the most important property of a `MapNode` is its `Profile`. This `Profile` determines how the map will appear, that is, what spatial projection will be used to render it. Please refer to the section on [Rendering Profiles](#rendering-profiles) for more.

### NodeLayer
Use Rocky's `NodeLayer` to wrap a `vsg::Node` in a Rocky Map layer. No magic here, but it makes it easy to toggle a group of nodes on and off and include that group in your Map model:
```c++
auto layer = NodeLayer::create(my_vsg_node);
...
map->add(layer);
```

### GeoTransform
If you don't want to use ECS entities, you can use the `GeoTransform` to position a `vsg::Node` using Map coordinates. A `GeoTransform` is just like any other VSG transform, but it takes a georeferenced `GeoPoint` location and you get things like horizon culling and topocentric coordinate frame support for free.
```c++
auto gt = GeoTransform::create();
gt->position = GeoPoint(SRS::WGS84, -112.0, 74.0);
gt->topocentric = true;
...
gt->addChild(myModel);
```

### EntityNode
Use the `EntityNode` to manage a collection of Rocky ECS Components in a VSG node. The entities' visibility will be automatically controlled by the normal culling of the scene graph:
```c++
auto entityNode = EntityNode::create(registry);
entityNode->entities.emplace_back(...);
```
And of course you can combine the two and put an `EntityNode` inside a `NodeLayer`. Opening and closing the layer will show and hide the entities in the `EntityNode`.

## Creating your own Window & View
By default Rocky's `Application` object will create a main window and view for you.
If you need more fine-grained control over the view and the camera in a VulkanSceneGraph (VSG) application, you
can add your windows and views by hand. Here is an example:
```c++
rocky::Application app(argc, argv);

auto imagery = rocky::TMSImageLayer::create();
imagery->uri = "https://readymap.org/readymap/tiles/1.0.0/7/";
app.mapNode->map->add(imagery);

double nearFarRatio = 0.00001;
double R = app.mapNode->srs().ellipsoid().semiMajorAxis();

auto traits = vsg::WindowTraits::create(1920, 1080, "window");
auto window = vsg::Window::create(traits);

auto perspective = vsg::Perspective::create(
    30.0,
    (double)(window->extent2D().width) / (double)(window->extent2D().height),
    R * nearFarRatio,
    R * 10.0);

auto lookAt = vsg::LookAt::create(
    vsg::dvec3(R * 10.0, 0.0, 0.0),
    vsg::dvec3(0.0, 0.0, 0.0),
    vsg::dvec3(0.0, 0.0, 1.0));

auto camera = vsg::Camera::create(
    perspective,
    lookAt,
    vsg::ViewportState::create(window->extent2D()));

auto view = vsg::View::create(camera, app.scene);

app.display.addWindow(window, view);

app.viewer->addEventHandler(vsg::Trackball::create(camera));

app.renderContinuously = true;

return app.run();
```

## Controlling the Frame Loop
You can also skip the `Application` object altogether and run your own frame loop. Just be aware: the ECS-based Annotation system is managed by `Application` so it will not be available (unless you install and manage it yourself.)

Here's the framework:

```c++
#include <rocky/rocky.h>
...

auto viewer = vsg::Viewer::create();

auto contextOwner = rocky::VSGContextFactory::create(viewer);
auto context = contextOwner.get();

auto mapNode = rocky::MapNode::create(context);

// ... add the MapNode to your scene graph wherever you like
myScene->addChild(mapNode);

while (viewer->advanceToNextFrame())
{        
    viewer->handleEvents();
    viewer->update();
    viewer->recordAndSubmit();
    viewer->present();
}
```
If you want to add Rocky's stock `MapManipulator` to that Viewer to control the map:
```c++
viewer->addEventHandler(rocky::MapManipulator::create(mapNode, window, camera, context));
```

For a custom ECS configuration, create the registry with `Registry::create()`, pass it to `ECSNode::create(registry)`,
and add the systems your scene uses. Initialize them with the VSG context and call `ecs->update(context)` on each
update traversal. See [Application.cpp](src/rocky/vsg/Application.cpp) for the stock system setup.

## Rendering Profiles
The *Profile* determines how Map data will appear in the actual scene.

You can configure the rendering profile in your `MapNode`:
```c++
mapNode->profile = Profile("global-qsc");
```

The *Views* panel in `rocky_demo` has a drop-down to select the profile so you can see the difference. Toggle on *Show triangles* in the *Rendering* panel for a better look.

### global-geodetic
*global-geodetic* is the default profile. It loads quickly, but sacrifices some quality in the polar regions. This is the default since it closely matches many online data sources.<br/>
<img width="480" height="320" alt="global-geodetic" src="https://github.com/user-attachments/assets/2a07e68c-6881-4d4b-b743-4b5365b324f4" />

### global-qsc
*global-qsc* is a global 3D profile that is accurate worldwide including the polar regions. The trade-off can be slower loading speeds depending on your data. If you work in the polar regions or use polar stereographic data, this will be the better option.<br/>
<img width="480" height="320" alt="global-qsc" src="https://github.com/user-attachments/assets/adb12b63-9013-4fb0-b875-1a7b24b79d53" />

### spherical-mercator
*spherical-mercator* is an almost-global 2D profile for flat maps. This is the most common format for online "slippy" web maps like OpenStreetMap or Google Maps.<br/>
<img width="480" height="480" alt="spherical-mercator" src="https://github.com/user-attachments/assets/73a8867c-3654-4f92-b77b-87bb0d8b736e" />


## VSG and Math Functions
Rocky uses the [glm](https://github.com/g-truc/glm) library for math operations, whereas VulkanSceneGraph has its own math objects. Luckily they are practically identical
and it is easy to convert between them:
```c++
vsg::dvec3 vsg_input(...);
glm::dvec3 glm_value = to_glm(vsg_input); // convert from VSG to GLM
vsg::dvec3 vsg_value = to_vsg(glm_value); // convert from GLM to VSG
```

<br/><br/>

# Rocky and Qt

You can embed Rocky in a Qt widget. See the `rocky_demo_qt` example for details.

Both Qt5 and Qt6 are supported, based on the underlying support in [vsgQt](https://github.com/vsg-dev/vsgQt).

<img width="100%" alt="image" src="https://github.com/user-attachments/assets/84cda604-f617-4562-b208-6d049f8b5ee1">

<br/><br/>
# Acknowledgements

Thanks to these excellent open source projects that help make Rocky possible!
* [curl](https://github.com/curl/curl) (default HTTP backend)
* [cpp-httplib](https://github.com/yhirose/cpp-httplib) (optional HTTP backend)
* [entt](https://github.com/skypjack/entt)
* [GDAL](https://github.com/OSGeo/gdal) (optional)
* [glm](https://github.com/g-truc/glm)
* [ImGui](https://github.com/ocornut/imgui) (optional)
* [nlohmann-json](https://github.com/nlohmann/json)
* [openssl](https://github.com/openssl/openssl) (optional)
* [proj](https://github.com/OSGeo/PROJ)
* [slughorn](https://github.com/AlphaPixel/slughorn) (optional)
* [spdlog](https://github.com/gabime/spdlog)
* [sqlite3](https://github.com/sqlite/sqlite) (optional)
* [vsgXchange](https://github.com/vsg-dev/vsgXchange) (optional)
* [Vulkan SDK](https://vulkan.lunarg.com/sdk/home)
* [VulkanSceneGraph](https://github.com/vsg-dev/VulkanSceneGraph)
* [weejobs](https://github.com/pelicanmapping/weejobs) (embedded)
