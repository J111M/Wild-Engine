#include "Model.hpp"

#include "Tools/AssetNaming.hpp"
#include "Tools/TangentGeneration/MikktDataExtractor.hpp"

#include <glm/gtc/type_ptr.hpp>

#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/math.hpp>
#include <fastgltf/tools.hpp>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include "Tools/log.hpp"

#include <initializer_list>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <variant>

namespace Wild
{
    namespace
    {
        // Mesh and material names are exporter data, treat them as plain text
        std::string ToString(std::string_view text) { return std::string(text); }

        // Empty when every candidate is an exporter name like "Object_2"
        std::string FirstMeaningfulName(std::initializer_list<std::string> candidates)
        {
            for (const auto& name : candidates)
                if (!IsGenericName(name)) return name;
            return {};
        }
    } // namespace

    Model::Model(std::filesystem::path filePath, Entity parent)
    {
        m_filePath = filePath.parent_path().string() + "/";
        m_sourcePath = filePath.string();
        m_displayName = AssetDisplayName(filePath);
        if (m_displayName.empty()) m_displayName = "Model";

        // An owner that already has a name keeps it, it may come from a saved scene
        auto& registry = engine.GetECS()->GetRegistry();
        if (parent != entt::null && registry.valid(parent))
        {
            auto* ownerTransform = registry.try_get<Transform>(parent);
            if (ownerTransform && ownerTransform->Name.empty()) ownerTransform->Name = m_displayName;
        }

        // Assets that list an extension as required fail to parse unless it is enabled here
        constexpr auto extensions = fastgltf::Extensions::KHR_texture_transform | fastgltf::Extensions::KHR_lights_punctual |
                                    fastgltf::Extensions::KHR_materials_unlit |
                                    fastgltf::Extensions::KHR_materials_emissive_strength;
        fastgltf::Parser parser{extensions};

        auto data = fastgltf::GltfDataBuffer::FromPath(filePath);

        if (data.error() != fastgltf::Error::None)
        {
            WD_WARN("Model could not be loaded: {}", filePath.string());
            return;
        }

        auto asset = parser.loadGltf(data.get(), filePath.parent_path(), fastgltf::Options::LoadExternalBuffers);

        if (auto error = asset.error(); error != fastgltf::Error::None)
        {
            WD_WARN("Model could not be loaded: {}", filePath.string());
            WD_WARN("fastgltf error: {}", fastgltf::getErrorMessage(error));
            return;
        }

        Load(asset.get(), parent);
    }

    void Model::Load(fastgltf::Asset& model, Entity parent)
    {
        for (uint32_t node : model.scenes[0].nodeIndices)
        {
            LoadNode(model, node, parent);
        }
    }

    // Node names win over mesh names, which are often shared data names ("Plane.498" for "ship_pinnace_hull")
    std::string Model::MeshNodeName(fastgltf::Asset& model, const fastgltf::Node& node)
    {
        const auto& mesh = model.meshes[node.meshIndex.value()];

        std::string material;
        if (mesh.primitives.size() == 1 && mesh.primitives[0].materialIndex.has_value())
            material = ToString(model.materials[mesh.primitives[0].materialIndex.value()].name);

        std::string name = FirstMeaningfulName({ToString(node.name), ToString(mesh.name), material});
        if (name.empty()) name = m_displayName + " " + std::to_string(++m_fallbackCount);
        return name;
    }

    std::string Model::PlainNodeName(const fastgltf::Node& node, uint32_t depth)
    {
        std::string name = ToString(node.name);
        if (!IsGenericName(name)) return name;

        if (depth == 0) return m_displayName + " root";
        return m_displayName + " group " + std::to_string(++m_fallbackCount);
    }

    void Model::LoadNode(fastgltf::Asset& model, uint32_t nodeIndex, Entity parent, uint32_t depth)
    {
        auto& node = model.nodes[nodeIndex];
        auto nodeEntity = engine.GetECS()->CreateEntity();

        auto& transform = engine.GetECS()->AddComponent<Transform>(nodeEntity, glm::vec3(0, 0, 0), nodeEntity);
        const std::string nodeName = node.meshIndex.has_value() ? MeshNodeName(model, node) : PlainNodeName(node, depth);
        transform.Name = nodeName;

        if (parent != entt::null) { transform.SetParent(parent); }

        auto matrix = fastgltf::getTransformMatrix(node);

        transform.SetFromMatrix(glm::make_mat4(matrix.data()));

        // Recurse over child nodes, they are parented to this node so its transform is applied to them
        for (const auto childIndex : node.children)
            LoadNode(model, static_cast<uint32_t>(childIndex), nodeEntity, depth + 1);

        if (!node.meshIndex.has_value())
        {
            WD_INFO("Mesh Index is -1!");
            return;
        }

        auto& mesh = model.meshes[node.meshIndex.value()];

        uint32_t primitiveIndex = 0;
        for (auto& primitive : mesh.primitives)
        {
            // Identifies this exact piece of geometry across model loads
            std::string cacheKey =
                m_sourcePath + "#" + std::to_string(node.meshIndex.value()) + "/" + std::to_string(primitiveIndex++);

            if (mesh.primitives.size() == 1)
            {
                auto meshResource = GetOrLoadMesh(model, primitive, cacheKey);
                engine.GetECS()->AddComponent<MeshComponent>(nodeEntity, meshResource);

                // Every copy gets its own TLAS instance, the BLAS is shared
                if (engine.GetGfxContext()->GetCapabilities().SupportsRayTracing()) { AddMeshToTlas(*meshResource, transform); }
            }
            else
            {
                std::string partName;
                if (primitive.materialIndex.has_value())
                {
                    std::string material = ToString(model.materials[primitive.materialIndex.value()].name);
                    if (!IsGenericName(material)) partName = material;
                }
                if (partName.empty()) partName = nodeName + " part " + std::to_string(primitiveIndex); // Already incremented, so 1 based

                LoadPrimitive(model, primitive, nodeEntity, cacheKey, partName);
            }
        }
    }

    void Model::LoadPrimitive(fastgltf::Asset& model, fastgltf::Primitive& primitive, Entity parent, const std::string& cacheKey,
                              const std::string& name)
    {
        auto primitiveEntity = engine.GetECS()->CreateEntity();

        auto& transform = engine.GetECS()->AddComponent<Transform>(primitiveEntity, glm::vec3(0, 0, 0), primitiveEntity);
        transform.Name = name;

        if (parent != entt::null) { transform.SetParent(parent); }

        auto meshResource = GetOrLoadMesh(model, primitive, cacheKey);
        engine.GetECS()->AddComponent<MeshComponent>(primitiveEntity, meshResource);

        // Every copy gets its own TLAS instance, the BLAS is shared
        if (engine.GetGfxContext()->GetCapabilities().SupportsRayTracing()) { AddMeshToTlas(*meshResource, transform); }
    }

    std::shared_ptr<Mesh> Model::GetOrLoadMesh(fastgltf::Asset& model, fastgltf::Primitive& primitive,
                                               const std::string& cacheKey)
    {
        auto& resourceSystem = engine.GetResourceSystems().m_meshResourceSystem;

        // Already loaded by an earlier copy of this model: reuse the GPU
        // buffers and material, skip the vertex and texture loading entirely
        if (auto cached = resourceSystem->GetResource(cacheKey))
        {
            WD_INFO("Mesh reused from resource cache: {}", cacheKey);
            return cached;
        }

        std::vector<Vertex> meshVertex{};
        std::vector<uint32_t> meshIndices{};

        LoadMeshData(model, primitive, meshVertex, meshIndices);

        auto meshResource = resourceSystem->GetOrCreateResource(cacheKey, meshVertex, meshIndices);

        auto material = LoadMaterials(model, primitive);
        meshResource->SetMaterial(material);

        return meshResource;
    }

    void Model::LoadMeshData(fastgltf::Asset& model, fastgltf::Primitive& primitive, std::vector<Vertex>& vertexData,
                             std::vector<uint32_t>& indicesData)
    {
        {
            fastgltf::Accessor& indexAccessor = model.accessors[primitive.indicesAccessor.value()];

            // const auto& bufferView = model.bufferViews[indexAccessor];
            // const auto& buffer = model.buffers[bufferView.bufferIndex];

            // Read raw index data
            // const uint8_t* data = reinterpret_cast<const uint8_t*>(buffer.data.data()) + bufferView.byteOffset +
            // indexAccessor.byteOffset;

            size_t count = indexAccessor.count;
            indicesData.reserve(count);

            switch (indexAccessor.componentType)
            {
            case fastgltf::ComponentType::UnsignedByte:
                fastgltf::iterateAccessor<std::uint8_t>(
                    model, indexAccessor, [&](std::uint8_t idx) { indicesData.push_back(static_cast<uint32_t>(idx)); });
                break;
            case fastgltf::ComponentType::UnsignedShort:
                fastgltf::iterateAccessor<std::uint16_t>(
                    model, indexAccessor, [&](std::uint16_t idx) { indicesData.push_back(static_cast<uint32_t>(idx)); });
                break;
            case fastgltf::ComponentType::UnsignedInt:
                fastgltf::iterateAccessor<std::uint32_t>(
                    model, indexAccessor, [&](std::uint32_t idx) { indicesData.push_back(idx); });
                break;
            default:
                throw std::runtime_error("Unsupported index format");
            }

            // Load Vertices
            {
                fastgltf::Accessor& posAccessor = model.accessors[primitive.findAttribute("POSITION")->accessorIndex];
                vertexData.resize(vertexData.size() + posAccessor.count);

                fastgltf::iterateAccessorWithIndex<glm::vec3>(model, posAccessor, [&](glm::vec3 v, size_t index) {
                    Vertex newVertex;

                    newVertex.position = v;
                    newVertex.color = glm::vec3{1.0f};
                    newVertex.normal = glm::vec3{0.0f};
                    newVertex.uv = glm::vec2(0.0f, 0.0f);
                    vertexData[index] = newVertex;
                });
            }

            // Load colors
            {
                auto colors = primitive.findAttribute("COLOR_0");
                if (colors != primitive.attributes.end())
                {
                    auto& colorAccessor = model.accessors[(*colors).accessorIndex];
                    if (colorAccessor.type == fastgltf::AccessorType::Vec3)
                    {
                        fastgltf::iterateAccessorWithIndex<glm::vec3>(
                            model, colorAccessor, [&](glm::vec3 v, size_t index) { vertexData[index].color = v; });
                    }
                    else
                    {
                        fastgltf::iterateAccessorWithIndex<glm::vec4>(model, colorAccessor, [&](glm::vec4 v, size_t index) {
                            vertexData[index].color = glm::vec3(v.x, v.y, v.z);
                        });
                    }
                }
            }

            // Load normals
            {
                auto normals = primitive.findAttribute("NORMAL");
                if (normals != primitive.attributes.end())
                {

                    fastgltf::iterateAccessorWithIndex<glm::vec3>(
                        model, model.accessors[(*normals).accessorIndex], [&](glm::vec3 v, size_t index) {
                            vertexData[index].normal = glm::vec3(v.x, v.y, v.z);
                        });
                }
            }

            // Load UVs
            {
                auto uv = primitive.findAttribute("TEXCOORD_0");
                if (uv != primitive.attributes.end())
                {

                    fastgltf::iterateAccessorWithIndex<glm::vec2>(model,
                                                                  model.accessors[(*uv).accessorIndex],
                                                                  [&](glm::vec2 v, size_t index) { vertexData[index].uv = v; });
                }
            }

            // Load tangents
            {
                auto tangentAttr = primitive.findAttribute("TANGENT");
                if (tangentAttr != primitive.attributes.end())
                {
                    fastgltf::iterateAccessorWithIndex<glm::vec4>(
                        model, model.accessors[(*tangentAttr).accessorIndex], [&](glm::vec4 v, size_t index) {
                            vertexData[index].tangent = v;
                        });
                }
                else
                {
                    MikktDataExtractor userData{vertexData, indicesData};

                    SMikkTSpaceInterface mikktInterface{};
                    mikktInterface.m_getNumFaces = MikktDataExtractor::GetNumFaces;
                    mikktInterface.m_getNumVerticesOfFace = MikktDataExtractor::GetNumVerticesOfFace;
                    mikktInterface.m_getPosition = MikktDataExtractor::GetPosition;
                    mikktInterface.m_getNormal = MikktDataExtractor::GetNormal;
                    mikktInterface.m_getTexCoord = MikktDataExtractor::GetTexCoord;
                    mikktInterface.m_setTSpace = MikktDataExtractor::SetTSpace;

                    SMikkTSpaceContext ctx{};
                    ctx.m_pInterface = &mikktInterface;
                    ctx.m_pUserData = &userData;

                    if (!genTangSpaceDefault(&ctx)) { WD_WARN("Failed to load and create tangents."); }
                }
            }
        }
    }

    Material Model::LoadMaterials(fastgltf::Asset& model, fastgltf::Primitive& primitive)
    {
        Material materials;

        // Without a material the defaults are used, which renders as plain white
        if (!primitive.materialIndex.has_value())
        {
            WD_WARN("No material found.");
            return materials;
        }

        auto& material = model.materials[primitive.materialIndex.value()];

        // Textures are cached by file path, models sharing a texture (or the
        // same model loaded twice) reuse the GPU resource
        auto& textureSystem = engine.GetResourceSystems().m_textureResourceSystem;

        materials.roughness = material.pbrData.roughnessFactor;
        materials.metallic = material.pbrData.metallicFactor;
        materials.emissiveStrength = material.emissiveStrength;
        materials.emissiveFactor = glm::vec3(material.emissiveFactor[0], material.emissiveFactor[1], material.emissiveFactor[2]);
        materials.baseColor = glm::vec4(material.pbrData.baseColorFactor[0],
                                        material.pbrData.baseColorFactor[1],
                                        material.pbrData.baseColorFactor[2],
                                        material.pbrData.baseColorFactor[3]);

        if (material.pbrData.baseColorTexture.has_value())
        {
            auto& gltfTexture = model.textures[material.pbrData.baseColorTexture->textureIndex];
            size_t imageIndex = gltfTexture.imageIndex.value();
            auto& image = model.images[imageIndex];

            auto& uri = std::get<fastgltf::sources::URI>(image.data);

            std::string file = m_filePath + (std::string)uri.uri.string();

            materials.m_albedo = textureSystem->GetOrCreateResource(file, file, TextureType::TEXTURE_2D);
        }

        if (material.pbrData.metallicRoughnessTexture.has_value())
        {
            auto& gltfTexture = model.textures[material.pbrData.metallicRoughnessTexture->textureIndex];
            size_t imageIndex = gltfTexture.imageIndex.value();
            auto& image = model.images[imageIndex];

            auto& uri = std::get<fastgltf::sources::URI>(image.data);

            std::string file = m_filePath + (std::string)uri.uri.string();

            materials.m_roughnessMetallic = textureSystem->GetOrCreateResource(file, file, TextureType::TEXTURE_2D);
        }

        if (material.emissiveTexture.has_value())
        {
            auto& gltfTexture = model.textures[material.emissiveTexture->textureIndex];
            size_t imageIndex = gltfTexture.imageIndex.value();
            auto& image = model.images[imageIndex];

            auto& uri = std::get<fastgltf::sources::URI>(image.data);

            std::string file = m_filePath + (std::string)uri.uri.string();

            materials.m_emissive = textureSystem->GetOrCreateResource(file, file, TextureType::TEXTURE_2D);
        }

        if (material.occlusionTexture.has_value())
        {
            auto& gltfTexture = model.textures[material.occlusionTexture->textureIndex];
            size_t imageIndex = gltfTexture.imageIndex.value();
            auto& image = model.images[imageIndex];

            auto& uri = std::get<fastgltf::sources::URI>(image.data);

            std::string file = m_filePath + (std::string)uri.uri.string();

            materials.m_occlusion = textureSystem->GetOrCreateResource(file, file, TextureType::TEXTURE_2D);
        }

        if (material.normalTexture.has_value())
        {
            auto& gltfTexture = model.textures[material.normalTexture->textureIndex];
            size_t imageIndex = gltfTexture.imageIndex.value();
            auto& image = model.images[imageIndex];

            auto& uri = std::get<fastgltf::sources::URI>(image.data);

            std::string file = m_filePath + (std::string)uri.uri.string();

            materials.m_normal = textureSystem->GetOrCreateResource(file, file, TextureType::TEXTURE_2D);
        }

        return materials;
    }

    void Model::AddMeshToTlas(Mesh& mesh, Transform& transform)
    {
        auto as = engine.GetAccelerationStructureManager();

        // The BLAS and mesh info describe the geometry itself, so they are
        // built once per mesh and shared between all copies of the model
        if (!mesh.HasAccelerationData())
        {
            D3D12_RAYTRACING_GEOMETRY_DESC geometryDesc = {};
            geometryDesc.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            geometryDesc.Triangles.IndexBuffer = mesh.GetIndexBuffer()->GetIBView()->GetGPUVirtualAddress();
            geometryDesc.Triangles.IndexCount =
                static_cast<UINT>(mesh.GetIndexBuffer()->GetBuffer()->GetDesc().Width) / sizeof(uint32_t);
            geometryDesc.Triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
            geometryDesc.Triangles.Transform3x4 = 0;
            geometryDesc.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
            geometryDesc.Triangles.VertexCount =
                static_cast<UINT>(mesh.GetVertexBuffer()->GetBuffer()->GetDesc().Width) / sizeof(Vertex);
            geometryDesc.Triangles.VertexBuffer.StartAddress = mesh.GetVertexBuffer()->GetVBView()->GetGPUVirtualAddress();
            geometryDesc.Triangles.VertexBuffer.StrideInBytes = sizeof(Vertex);

            geometryDesc.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;

            const uint32_t blasIndex =
                as->AddBottomLevelAS(&geometryDesc, 1, D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE);

            MeshInstanceInfo infoDesc{};

            auto meshAlloc = engine.GetGfxContext()->GetCbvSrvUavAllocator();

            // Slot 0 is not used so skip it
            infoDesc.vbHandle =
                meshAlloc->CreateMesh(mesh.GetVertexBuffer()->GetBuffer(), mesh.GetVertexCount() * sizeof(Vertex)) - 1;
            infoDesc.ibHandle =
                meshAlloc->CreateMesh(mesh.GetIndexBuffer()->GetBuffer(), mesh.GetDrawCount() * sizeof(uint32_t)) - 1;

            const auto& material = mesh.GetMaterial();
            if (material.m_albedo) infoDesc.albedoView = material.m_albedo->GetSrv()->BindlessView();

            if (material.m_normal) infoDesc.normalView = material.m_normal->GetSrv()->BindlessView();

            if (material.m_roughnessMetallic)
                infoDesc.roughnessMetallicView = material.m_roughnessMetallic->GetSrv()->BindlessView();

            if (material.m_emissive) infoDesc.emissiveView = material.m_emissive->GetSrv()->BindlessView();

            if (material.m_occlusion) infoDesc.ambientOcclussionView = material.m_occlusion->GetSrv()->BindlessView();

            infoDesc.emissiveStrength = material.emissiveStrength;
            infoDesc.emissiveFactor[0] = material.emissiveFactor.x;
            infoDesc.emissiveFactor[1] = material.emissiveFactor.y;
            infoDesc.emissiveFactor[2] = material.emissiveFactor.z;
            infoDesc.metallic = material.metallic;
            infoDesc.roughness = material.roughness;
            infoDesc.baseColor[0] = material.baseColor.r;
            infoDesc.baseColor[1] = material.baseColor.g;
            infoDesc.baseColor[2] = material.baseColor.b;
            infoDesc.baseColor[3] = material.baseColor.a;

            mesh.SetAccelerationData(blasIndex, as->AddMeshInfo(infoDesc));
        }

        // Each copy still gets its own TLAS instance with its own transform
        const uint32_t tlasIndex = as->AddTopLevelAS(mesh.GetBlasIndex(), transform.GetWorldMatrix(), mesh.GetMeshInfoIndex());

        transform.SetTlasIndex(tlasIndex);
    }
} // namespace Wild
