/**
 * rocky c++
 * Copyright 2025 Pelican Mapping
 * MIT License
 */
#include "SkyNode.h"
#include "VSGUtils.h"
#include "ViewDependentState.h"
#include "ShaderDefines.h"
#include <rocky/Ellipsoid.h>
#include <rocky/Ephemeris.h>

using namespace ROCKY_NAMESPACE;

#define LC "[SkyNode] "

#define ATMO_UBO_BINDING 0

namespace
{
    struct SkyUniforms
    {
        glm::fvec2 ellipsoidAxes = { 0.0f, 0.0f };
        float padding[2];
    };
    static_assert(sizeof(SkyUniforms) % 16 == 0, "SkyUniforms must be a multiple of 16 bytes in size");


    vsg::ref_ptr<vsg::Command> makeEllipsoid(
        const SRS& worldSRS,
        float thickness,
        bool with_tex_coords,
        bool with_normals)
    {
        auto geodeticSRS = worldSRS.geodeticSRS();
        SRSOperation geodeticToGeocentric = geodeticSRS.to(worldSRS);

        int latSegments = 40;
        int lonSegments = 2 * latSegments;
        int num_verts = (latSegments + 1) * (lonSegments);
        int num_indices = (latSegments * lonSegments * 6);

        vsg::DataList arrays;
        vsg::ref_ptr<vsg::vec3Array> verts, normals;
        vsg::ref_ptr<vsg::vec2Array> uvs;

        verts = vsg::vec3Array::create(num_verts);
        arrays.push_back(verts);

        if (with_tex_coords) {
            uvs = vsg::vec2Array::create(num_verts);
            arrays.push_back(uvs);
        }

        if (with_normals) {
            normals = vsg::vec3Array::create(num_verts);
            arrays.push_back(normals);
        }

        auto indices = vsg::ushortArray::create(num_indices);

        double segmentSize = 180.0 / (double)latSegments;

        int iptr = 0;
        for (int y = 0; y <= latSegments; ++y)
        {
            double lat = -90.0 + segmentSize * (double)y;

            for (int x = 0; x < lonSegments; ++x)
            {
                int vptr = (y * lonSegments) + x;
                double lon = -180.0 + segmentSize * (double)x;

                vsg::dvec3 g;
                geodeticToGeocentric.transform(glm::dvec3(lon, lat, thickness), g);
                verts->set(vptr, vsg::vec3(g.x, g.y, g.z));

                if (with_tex_coords)
                {
                    double s = (lon + 180) / 360.0;
                    double t = (lat + 90.0) / 180.0;
                    uvs->set(vptr, vsg::vec2(s, t));
                }

                if (with_normals)
                {
                    auto normal = vsg::normalize(vsg::vec3(g.x, g.y, g.z));
                    normals->set(vptr, normal);
                }

                if (y < latSegments)
                {
                    int x_plus_1 = x < lonSegments - 1 ? x + 1 : 0;
                    int y_plus_1 = y + 1;
                    indices->set(iptr++, y * lonSegments + x);
                    indices->set(iptr++, y * lonSegments + x_plus_1);
                    indices->set(iptr++, y_plus_1 * lonSegments + x);

                    indices->set(iptr++, y * lonSegments + x_plus_1);
                    indices->set(iptr++, y_plus_1 * lonSegments + x_plus_1);
                    indices->set(iptr++, y_plus_1 * lonSegments + x);
                }
            }
        }

        auto command = vsg::VertexIndexDraw::create();
        command->assignArrays(arrays);
        command->assignIndices(indices);
        command->indexCount = static_cast<uint32_t>(indices->size());
        command->instanceCount = 1;
        return command;
    }

#define ATMOSPHERE_VERT_SHADER "shaders/rocky.atmo.sky.vert"
#define ATMOSPHERE_FRAG_SHADER "shaders/rocky.atmo.sky.frag"

    vsg::ref_ptr<vsg::ShaderSet> makeAtmoShaderSet(VSGContext context)
    {
        auto vertexShader = vsg::ShaderStage::read(
            VK_SHADER_STAGE_VERTEX_BIT,
            "main",
            vsg::findFile(ATMOSPHERE_VERT_SHADER, context->searchPaths),
            context->readerWriterOptions);

        if (!vertexShader)
        {
            Log()->warn("Failed to load shader: {}", ATMOSPHERE_VERT_SHADER);
            return {};
        }

        auto fragmentShader = vsg::ShaderStage::read(
            VK_SHADER_STAGE_FRAGMENT_BIT,
            "main",
            vsg::findFile(ATMOSPHERE_FRAG_SHADER, context->searchPaths),
            context->readerWriterOptions);

        if (!fragmentShader)
        {
            Log()->warn("Failed to load shader: {}", ATMOSPHERE_FRAG_SHADER);
            return {};
        }

        auto shaderSet = vsg::ShaderSet::create(vsg::ShaderStages{ vertexShader, fragmentShader });

        shaderSet->addAttributeBinding("in_vertex", "", 0, VK_FORMAT_R32G32B32_SFLOAT, vsg::vec3Array::create(1));

        // Atmosphere UBO at set 0, binding 0
        shaderSet->addDescriptorBinding("u_atmo", "", 0, ATMO_UBO_BINDING,
            VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
            VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, {});

        // View-dependent data (lights) - needed in fragment shader for sun direction
        addViewDependentStateToShaderSet(shaderSet);

        // Push constants available in both vertex and fragment stages
        shaderSet->addPushConstantRange("pc", "", VK_SHADER_STAGE_ALL, 0, 128);

        return shaderSet;
    }


    vsg::ref_ptr<vsg::StateGroup> makeAtmoStateGroup(
        VSGContext vsgcontext,
        vsg::ref_ptr<vsg::DescriptorBuffer> skyUBO)
    {
        auto shaderSet = makeAtmoShaderSet(vsgcontext);
        if (!shaderSet)
        {
            Log()->warn(LC "Failed to create shader set!");
            return { };
        }

        auto pipelineConfig = vsg::GraphicsPipelineConfig::create(shaderSet);
        auto& defines = pipelineConfig->shaderHints->defines;

        pipelineConfig->enableArray("in_vertex", VK_VERTEX_INPUT_RATE_VERTEX, 12);

        // Enable atmosphere UBO and view-dependent data
        pipelineConfig->enableDescriptor("u_atmo");

        enableViewDependentStateUniforms(pipelineConfig);

        struct SetPipelineStates : public vsg::Visitor
        {
            void apply(vsg::Object& object) override {
                object.traverse(*this);
            }
            void apply(vsg::RasterizationState& state) override {
                state.cullMode = VK_CULL_MODE_FRONT_BIT;
            }
            void apply(vsg::DepthStencilState& state) override {
                state.depthCompareOp = VK_COMPARE_OP_ALWAYS;
                state.depthWriteEnable = VK_FALSE;
            }
            void apply(vsg::ColorBlendState& state) override {
                // Additive blending: sky color is added on top of existing scene.
                // This works because the sky dome renders with depthCompare=ALWAYS
                // and depth write disabled, so it composites over everything.
                // Rays that hit the planet output (0,0,0) which adds nothing.
                state.attachments = vsg::ColorBlendState::ColorBlendAttachments{
                    { true,
                      VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD,
                      VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD,
                      VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT }
                };
            }
        };
        vsg::visit<SetPipelineStates>(pipelineConfig);

        if (vsgcontext->sharedObjects)
            vsgcontext->sharedObjects->share(pipelineConfig, [](auto gpc) { gpc->init(); });
        else
            pipelineConfig->init();

        // Create descriptor set with the atmosphere UBO
        auto descriptorSet = vsg::DescriptorSet::create(
            pipelineConfig->layout->setLayouts[0],
            vsg::Descriptors{ skyUBO }
        );

        auto bindDescriptorSet = vsg::BindDescriptorSet::create(
            VK_PIPELINE_BIND_POINT_GRAPHICS,
            pipelineConfig->layout,
            0,
            descriptorSet
        );

        auto stategroup = vsg::StateGroup::create();
        stategroup->add(pipelineConfig->bindGraphicsPipeline);
        stategroup->add(bindDescriptorSet);
        stategroup->add(vsg::BindViewDescriptorSets::create(VK_PIPELINE_BIND_POINT_GRAPHICS, 
            pipelineConfig->layout, DESCRIPTOR_SET_VDS));

        return stategroup;
    }


    vsg::ref_ptr<vsg::Node> makeAtmosphere(
        const SRS& srs,
        float thickness,
        VSGContext vsgcontext,
        vsg::ref_ptr<vsg::DescriptorBuffer> atmosDescriptor)
    {
        const bool with_texcoords = false;
        const bool with_normals = false;

        auto stategroup = makeAtmoStateGroup(vsgcontext, atmosDescriptor);
        if (!stategroup)
        {
            Log()->warn(LC "Failed to make state group!");
            return { };
        }

        auto geometry = makeEllipsoid(srs, thickness, with_texcoords, with_normals);

        stategroup->addChild(geometry);

        return stategroup;
    }
}

SkyNode::SkyNode(const VSGContext c) :
    _context(c)
{
    setWorldSRS(SRS::ECEF);
}

void
SkyNode::setWorldSRS(const SRS& srs)
{
    if (srs.valid())
    {
        children.clear();

        // some ambient light:
        ambient = vsg::AmbientLight::create();
        ambient->name = "Sky Ambient";
        ambient->color = { 1.0f, 1.0f, 1.0f };
        ambient->intensity = 0.03f;
        addChild(ambient);

        // the sun:
        auto sun_data = rocky::Ephemeris().sunPosition(rocky::DateTime());
        sun = vsg::DirectionalLight::create();
        sun->name = "Sol";
        sun->direction = to_vsg(-glm::normalize(sun_data.geocentric));
        sun->color = { 1.0f, 1.0f, 1.0f };
        sun->intensity = 1.0f;
        addChild(sun);

        if (!_skyData)
        {
            // Create the atmosphere uniform buffer
            _skyData = vsg::ubyteArray::create(sizeof(SkyUniforms));
            _skyData->properties.dataVariance = vsg::DYNAMIC_DATA;
            auto& uniforms = *static_cast<SkyUniforms*>(_skyData->dataPointer());
            uniforms = SkyUniforms();

            auto& ellipsoid = srs.geodeticSRS().ellipsoid();
            uniforms.ellipsoidAxes = { (float)ellipsoid.semiMajorAxis(), (float)ellipsoid.semiMinorAxis() };

            // Create descriptor for sky dome pipeline (binding 0)
            _skyUBO = vsg::DescriptorBuffer::create(_skyData, ATMO_UBO_BINDING);
        }
        
        // the atmosphere:
        const float earth_atmos_thickness = 100000.0; // 100km (match ATMO_THICKNESS in shader)
        _atmosphere = makeAtmosphere(srs, earth_atmos_thickness, _context, _skyUBO);
        setShowAtmosphere(true);
    }
}

void
SkyNode::setShowAtmosphere(bool show)
{
    if (_atmosphere)
    {
        auto iter = std::find(children.begin(), children.end(), _atmosphere);

        if (iter == children.end() && show == true)
        {
            addChild(_atmosphere);

            // activate in shaders
            _context->shaderCompileSettings->defines.insert("ROCKY_HAS_ATMOSPHERE");
            // TODO: dirty shaders
        }
        else if (iter != children.end() && show == false)
        {
            children.erase(iter);

            // activate in shaders
#if VSG_API_VERSION_GREATER_EQUAL(1, 1, 18)
            _context->shaderCompileSettings->defines.values.erase("ROCKY_HAS_ATMOSPHERE");
#else
            _context->shaderCompileSettings->defines.erase("ROCKY_HAS_ATMOSPHERE");
#endif
            // TODO: dirty shaders
        }
    }
}

void
SkyNode::setDateTime(const DateTime& value)
{
    auto sun_data = rocky::Ephemeris().sunPosition(value);
    //sun->position = { sun_data.geocentric.x, sun_data.geocentric.y, sun_data.geocentric.z };
    sun->direction = to_vsg(-glm::normalize(sun_data.geocentric));
}
