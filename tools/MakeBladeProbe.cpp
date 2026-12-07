#include "NifFile.hpp"

#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>

namespace
{
    using namespace nifly;

    void AddMarker(NifFile& nif, BSFadeNode& root, const char* name, Vector3 color, float radius)
    {
        auto& header = nif.GetHeader();
        auto marker = std::make_unique<NiNode>();
        marker->name.get() = name;
        auto* parent = marker.get();
        root.childRefs.AddBlockRef(header.AddBlock(std::move(marker)));

        std::vector<Vector3> normals{
            { 0, 0, 1 }, { 0, 0, -1 }, { 1, 0, 0 }, { 0, 1, 0 }, { -1, 0, 0 }, { 0, -1, 0 }
        };
        auto positions = normals;
        for (auto& position : positions) {
            position *= radius;
        }
        std::vector<Triangle> triangles{
            { 0, 2, 3 }, { 0, 3, 4 }, { 0, 4, 5 }, { 0, 5, 2 },
            { 1, 3, 2 }, { 1, 4, 3 }, { 1, 5, 4 }, { 1, 2, 5 }
        };
        std::vector<Vector2> uvs(positions.size(), Vector2(0.5f, 0.5f));

        auto geometry = std::make_unique<BSTriShape>();
        geometry->name.get() = std::string(name) + "_Mesh";
        auto version = NiVersion::getSSE();
        geometry->Create(version, &positions, &triangles, &uvs, &normals);
        geometry->SetSkinned(false);

        auto textures = std::make_unique<BSShaderTextureSet>(version);
        textures->textures[0].get() = R"(textures\SHLEIF\BladeProbe.dds)";
        auto shader = std::make_unique<BSLightingShaderProperty>(version);
        shader->shaderFlags1 = SLSF1_ZBUFFER_TEST | SLSF1_OWN_EMIT;
        shader->shaderFlags2 = SLSF2_DOUBLE_SIDED | SLSF2_ZBUFFER_WRITE;
        shader->emissiveColor = color;
        shader->emissiveMultiple = 2.0f;
        shader->textureSetRef.index = header.AddBlock(std::move(textures));

        geometry->ShaderPropertyRef()->index = header.AddBlock(std::move(shader));
        parent->childRefs.AddBlockRef(header.AddBlock(std::move(geometry)));
    }

    bool WriteMarkerTexture(const std::filesystem::path& output)
    {
        // Four by four BGRA DDS. A dark neutral diffuse map leaves the two emission colours legible.
        const std::array<std::uint32_t, 32> header{
            0x20534444, 124, 0x100F, 4, 4, 16, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            32, 0x41, 0, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000,
            0x1000, 0, 0, 0, 0
        };
        std::array<std::uint32_t, 16> pixels;
        pixels.fill(0xFF1A1A1A);
        std::ofstream file(output, std::ios::binary);
        file.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
        file.write(reinterpret_cast<const char*>(pixels.data()), sizeof(pixels));
        file.close();
        return file.good();
    }
}

int main(int argc, char** argv)
{
    if (argc != 3) {
        std::cerr << "Usage: shleif-blade-probe <output.nif> <output.dds>\n";
        return 1;
    }

    NifFile nif;
    auto version = NiVersion::getSSE();
    nif.Create(version);
    auto root = std::make_unique<BSFadeNode>();
    root->name.get() = "SHLEIF_BladeProbe";
    auto* markerRoot = root.get();
    nif.GetHeader().ReplaceBlock(0, std::move(root));
    AddMarker(nif, *markerRoot, "SHLEIF_BladeTip", { 0.02f, 0.65f, 1.0f }, 3.2f);
    AddMarker(nif, *markerRoot, "SHLEIF_BladeBase", { 1.0f, 0.02f, 0.35f }, 2.6f);

    const std::filesystem::path mesh(argv[1]);
    const std::filesystem::path texture(argv[2]);
    std::filesystem::create_directories(mesh.parent_path());
    std::filesystem::create_directories(texture.parent_path());
    NifSaveOptions options;
    options.optimize = false;
    if (nif.Save(mesh, options) != 0 || !WriteMarkerTexture(texture)) {
        std::cerr << "Could not write the blade markers\n";
        return 2;
    }

    NifFile check;
    if (check.Load(mesh) != 0 || check.GetShapes().size() != 2) {
        std::cerr << "Could not reopen the blade marker mesh\n";
        return 3;
    }
    for (auto* shape : check.GetShapes()) {
        const auto* parent = check.GetParentNode(shape);
        if (!parent || !shape->name.get().starts_with(parent->name.get()) || shape->GetNumVertices() != 6) {
            std::cerr << "Invalid blade marker geometry\n";
            return 4;
        }
    }
}
