#include "NifFile.hpp"
#include "../src/Ribbon.h"
#include "../src/Effects.h"

#include <filesystem>
#include <iostream>
#include <memory>
#include <unordered_map>
#include <vector>

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 4) {
        std::cerr << "Usage: shleif-mesh <output.nif> [0|1|2] [Silver|Ember|Rime]\n";
        return 1;
    }
    const std::string slot = argc >= 3 ? argv[2] : "0";
    const std::string name = argc == 4 ? argv[3] : "Silver";
    if (std::none_of(shleif::effects.begin(), shleif::effects.end(), [&](const auto& e){ return e.name == name; })) return 1;
    if (slot != "0" && slot != "1" && slot != "2") return 1;

    using namespace nifly;
    NifFile nif;
    auto version = NiVersion::getSSE();
    nif.Create(version);
    auto& header = nif.GetHeader();

    auto root = std::make_unique<BSFadeNode>();
    root->name.get() = "SHLEIF";
    auto* rootNode = root.get();
    header.ReplaceBlock(0, std::move(root));

    auto meshFlags = std::make_unique<BSXFlags>();
    meshFlags->name.get() = "BSX";
    meshFlags->integerData = BSX_ANIMATED | BSX_NEEDS_TRANSFORM_UPDATES;
    rootNode->extraDataRefs.AddBlockRef(header.AddBlock(std::move(meshFlags)));

    auto material = std::make_unique<BSEffectShaderProperty>();
    material->sourceTexture = NiString("textures\\SHLEIF\\" + name + ".dds");
    material->shaderFlags1 = SLSF1_ZBUFFER_TEST | SLSF1_SKINNED | SLSF1_VERTEX_ALPHA;
    material->shaderFlags2 = SLSF2_DOUBLE_SIDED | SLSF2_VERTEX_COLORS;
    material->baseColor = Color4(1.0f, 1.0f, 1.0f, 1.0f);
    // Overlapping strokes fade independently, including on engines that share cloned materials.
    material->baseColorScale = 1.15f + 0.01f * (slot.front() - '0');

    auto alpha = std::make_unique<NiAlphaProperty>();
    // Enable blending, source alpha, inverse source alpha, depth sorting.
    alpha->flags = 1 | (6 << 1) | (7 << 5);

    std::vector<Vector3> positions;
    std::vector<Vector2> uvs;
    std::vector<Triangle> triangles;
    std::vector<int> boneIDs;
    std::vector<MatTransform> inverseBind;
    for (std::uint16_t row = 0; row < shleif::ribbonRows; ++row) {
        const auto u = static_cast<float>(row) / static_cast<float>(shleif::ribbonRows - 1);
        const auto x = u * 80.0f;
        // A shallow fold gives the sheet a profile in oblique views.
        for (int column = 0; column < 5; ++column) {
            const float v = column / 4.0f;
            const float fold = std::sin(v * 3.141593f) * (1.7f + std::sin(7*u + 3*v));
            positions.emplace_back(x, (1-v)*shleif::bindRowWidth, fold);
            uvs.emplace_back(u, v);
        }

        auto bone = std::make_unique<NiNode>();
        bone->name.get() = "SHLEIF_Row_" + std::to_string(row);
        // Initial bone positions collapse the ribbon before the first animated update.
        const auto id = header.AddBlock(std::move(bone));
        rootNode->childRefs.AddBlockRef(id);
        boneIDs.push_back(static_cast<int>(id));
        auto& bind = inverseBind.emplace_back();
        bind.Clear();
        bind.translation = { -x, 0.0f, 0.0f };
        if (row > 0) {
            for (int col = 0; col < 4; ++col) {
                const auto vertex = static_cast<std::uint16_t>(row * 5 + col);
                triangles.emplace_back(vertex - 5, vertex, vertex + 1);
                triangles.emplace_back(vertex - 5, vertex + 1, vertex - 4);
            }
        }
    }

    auto strip = std::make_unique<BSTriShape>();
    auto* mesh = strip.get();
    mesh->name.get() = "SHLEIF_Ribbon";
    const std::vector<Vector3> normals(positions.size(), Vector3(0.0f, 0.0f, -1.0f));
    mesh->Create(version, &positions, &triangles, &uvs, &normals);
    nif.SetColorsForShape(mesh, std::vector<Color4>(positions.size(), Color4(1.0f, 1.0f, 1.0f, 1.0f)));
    mesh->SetBounds({ { 0.0f, 0.0f, 0.0f }, 350.0f });
    mesh->ShaderPropertyRef()->index = header.AddBlock(std::move(material));
    mesh->AlphaPropertyRef()->index = header.AddBlock(std::move(alpha));
    rootNode->childRefs.AddBlockRef(header.AddBlock(std::move(strip)));

    auto skin = std::make_unique<NiSkinInstance>();
    skin->dataRef.index = header.AddBlock(std::make_unique<NiSkinData>());
    skin->skinPartitionRef.index = header.AddBlock(std::make_unique<NiSkinPartition>());
    skin->targetRef.index = 0;
    mesh->SkinInstanceRef()->index = header.AddBlock(std::move(skin));
    mesh->SetSkinned(true);
    nif.SetShapeBoneIDList(mesh, boneIDs);
    nif.SetShapeTransformGlobalToSkin(mesh, MatTransform{});
    const float half = shleif::bindRowWidth / 2.0f;
    for (std::size_t row = 0; row < shleif::ribbonRows; ++row) {
        nif.SetShapeTransformSkinToBone(mesh, static_cast<std::uint32_t>(row), inverseBind[row]);
        BoundingSphere boneBounds{ { 0.0f, half, 0.0f }, half + 1.0f };
        nif.SetShapeBoneBounds(mesh->name.get(), static_cast<std::uint32_t>(row), boneBounds);

        // The vertex buffer and NiSkinData both need weights. nifly builds the partition
        // bone palette from NiSkinData, and Skyrim uses that palette to pose the strip.
        std::unordered_map<std::uint16_t, float> boneWeights;
        std::vector<std::uint8_t> ids{ static_cast<std::uint8_t>(row) };
        std::vector<float> weights{ 1.0f };
        for (int column = 0; column < 5; ++column) {
            auto index = static_cast<std::uint16_t>(row*5 + column);
            boneWeights.emplace(index, 1.0f);
            nif.SetShapeVertWeights(mesh->name.get(), index, ids, weights);
        }
        nif.SetShapeBoneWeights(mesh->name.get(), static_cast<std::uint32_t>(row), boneWeights);
    }
    nif.SetDefaultPartition(mesh);
    nif.UpdateSkinPartitions(mesh);

    const std::filesystem::path output(argv[1]);
    std::filesystem::create_directories(output.parent_path());
    NifSaveOptions save;
    save.optimize = false;
    if (nif.Save(output, save) != 0) {
        std::cerr << "Could not write " << output << '\n';
        return 2;
    }

    NifFile verification;
    if (verification.Load(output) != 0 || !verification.IsValid()) {
        std::cerr << "Could not reopen " << output << '\n';
        return 3;
    }

    const auto shapes = verification.GetShapes();
    auto* saved = shapes.size() == 1 ? dynamic_cast<BSTriShape*>(shapes.front()) : nullptr;
    std::vector<int> savedBones;
    std::vector<Triangle> savedTriangles;
    if (!saved || !saved->HasVertices() || !saved->IsSkinned()
        || saved->GetNumVertices() != positions.size()
        || verification.GetShapeBoneIDList(saved, savedBones) != shleif::ribbonRows
        || !saved->GetTriangles(savedTriangles) || savedTriangles.size() != triangles.size()) {
        std::cerr << "Unexpected skin geometry in " << output << '\n';
        return 4;
    }
    const auto& savedHeader = verification.GetHeader();
    const auto* savedSkin = savedHeader.GetBlock<NiSkinInstance>(saved->SkinInstanceRef());
    const auto* savedData = savedSkin ? savedHeader.GetBlock(savedSkin->dataRef) : nullptr;
    const auto* savedPartition = savedSkin ? savedHeader.GetBlock(savedSkin->skinPartitionRef) : nullptr;
    if (!savedData || savedData->bones.size() != savedBones.size() || !savedData->hasVertWeights
        || !savedPartition || savedPartition->partitions.size() != 1) {
        std::cerr << "Missing skin weights or partition in " << output << '\n';
        return 5;
    }
    const auto& partition = savedPartition->partitions.front();
    if (partition.bones.size() != savedBones.size() || partition.numVertices != positions.size()
        || partition.triangles.size() != triangles.size() || partition.vertexMap.size() != positions.size()
        || partition.vertexWeights.size() != positions.size() || partition.boneIndices.size() != positions.size()) {
        std::cerr << "Incomplete Skyrim draw palette in " << output << '\n';
        return 6;
    }
    std::vector<bool> mapped(positions.size());
    for (std::size_t local = 0; local < partition.vertexMap.size(); ++local) {
        const auto vertex = partition.vertexMap[local];
        const auto paletteIndex = partition.boneIndices[local].i1;
        const auto& weight = partition.vertexWeights[local];
        if (vertex >= mapped.size() || mapped[vertex] || paletteIndex >= partition.bones.size()
            || partition.bones[paletteIndex] != vertex / 5
            || weight.w1 != 1.0f || weight.w2 != 0.0f || weight.w3 != 0.0f || weight.w4 != 0.0f) {
            std::cerr << "Incorrect partition weight for vertex " << vertex << '\n';
            return 7;
        }
        mapped[vertex] = true;
    }
    for (std::size_t row = 0; row < savedBones.size(); ++row) {
        auto* bone = savedHeader.GetBlock<NiNode>(savedBones[row]);
        MatTransform bind;
        const auto& authoredWeights = savedData->bones[row].vertexWeights;
        if (!bone || bone->name.get() != "SHLEIF_Row_" + std::to_string(row)
            || !verification.GetShapeTransformSkinToBone(saved, static_cast<std::uint32_t>(row), bind)
            || bind.translation.DistanceTo(inverseBind[row].translation) > 0.01f
            || authoredWeights.size() != 5) {
            std::cerr << "Unexpected skin binding in row " << row << '\n';
            return 8;
        }
        for (std::size_t vertex = row * 5; vertex < row * 5 + 5; ++vertex) {
            const auto& weights = saved->vertData[vertex];
            const Vector3 expectedLocal(0.0f, positions[vertex].y, positions[vertex].z);
            if (weights.weightBones[0] != row || weights.weights[0] != 1.0f
                || bind.ApplyTransform(weights.vert).DistanceTo(expectedLocal) > 0.05f) {
                std::cerr << "Unexpected skin binding at vertex " << vertex << '\n';
                return 9;
            }
        }
    }

    std::cout << output << ": " << positions.size() << " vertices, " << triangles.size()
              << " triangles, " << partition.bones.size() << " bones in the Skyrim draw palette\n";
}
