#include "NifFile.hpp"
#include "../src/Motes.h"
#include <filesystem>
#include <iostream>

int main(int argc, char** argv)
{
    using namespace nifly;
    if (argc < 2 || argc > 3) return 1;
    const std::string name = argc == 3 ? argv[2] : "Silver";
    const auto style = std::find_if(shleif::effects.begin(), shleif::effects.end(), [&](const auto& e){ return e.name == name; });
    if (style == shleif::effects.end()) return 1;
    auto texture = [&](bool haze) { return std::string("textures\\SHLEIF\\") + (haze ? style->vapor : style->flecks) + ".dds"; };
    NifFile nif;
    auto version = NiVersion::getSSE();
    nif.Create(version);
    auto& header = nif.GetHeader();
    auto root = std::make_unique<BSFadeNode>();
    root->name.get() = "SHLEIF_Air";
    auto* parent = root.get();
    header.ReplaceBlock(0, std::move(root));
    auto flags = std::make_unique<BSXFlags>();
    flags->name.get() = "BSX";
    flags->integerData = BSX_ANIMATED | BSX_NEEDS_TRANSFORM_UPDATES;
    parent->extraDataRefs.AddBlockRef(header.AddBlock(std::move(flags)));
    for (std::size_t i = 0; i < shleif::moteSlots; ++i) {
        const bool smoke = i < shleif::smokeSlots;
        const float width = smoke ? 1.85f : 2.1f;
        const float height = smoke ? 0.72f : 1.10f;
        const std::vector<Vector3> vertices{ {-width,0,-height}, {width,0,-height},
            {width,0,height}, {-width,0,height} };
        const std::vector<Triangle> triangles{ {0,1,2}, {0,2,3} };
        const float tile = 0.5f;
        const float u = (i % 2)*tile;
        const float v = ((i / 2) % 2)*tile;
        const std::vector<Vector2> uv{ {u,v+tile},{u+tile,v+tile},{u+tile,v},{u,v} };
        const std::vector<Vector3> normals(4, Vector3(0,-1,0));
        auto shape = std::make_unique<BSTriShape>();
        shape->name.get() = "SHLEIF_Mote_" + std::to_string(i);
        shape->Create(version, &vertices, &triangles, &uv, &normals);
        shape->SetSkinned(false);
        auto shader = std::make_unique<BSEffectShaderProperty>();
        shader->sourceTexture = NiString(texture(smoke));
        shader->shaderFlags1 = SLSF1_ZBUFFER_TEST;
        shader->shaderFlags2 = SLSF2_DOUBLE_SIDED;
        shader->baseColor = Color4(1,1,1,1);
        // Each slot has its own material for its fade and a slightly different reflectance.
        shader->baseColorScale = (smoke ? 1.10f : 1.75f) + 0.004f * static_cast<float>(i);
        auto alpha = std::make_unique<NiAlphaProperty>();
        alpha->flags = 1 | (6 << 1) | ((smoke ? 7 : 0) << 5);
        shape->ShaderPropertyRef()->index = header.AddBlock(std::move(shader));
        shape->AlphaPropertyRef()->index = header.AddBlock(std::move(alpha));
        parent->childRefs.AddBlockRef(header.AddBlock(std::move(shape)));
    }
    const std::filesystem::path out(argv[1]);
    std::filesystem::create_directories(out.parent_path());
    NifSaveOptions options;
    options.optimize = false;
    if (nif.Save(out, options)) return 2;
    NifFile check;
    if (check.Load(out) || check.GetShapes().size() != shleif::moteSlots) return 3;
    for (std::size_t i = 0; i < shleif::moteSlots; ++i) {
        auto* shape = check.FindBlockByName<BSTriShape>("SHLEIF_Mote_" + std::to_string(i));
        auto* shader = shape ? dynamic_cast<BSEffectShaderProperty*>(check.GetShader(shape)) : nullptr;
        if (!shader || shape->IsSkinned() || shape->GetNumVertices() != 4 ||
            shader->sourceTexture.get() != texture(i < shleif::smokeSlots)) return 4;
    }
    std::cout << "Verified " << shleif::moteSlots << " transparent particle cards\n";
}
