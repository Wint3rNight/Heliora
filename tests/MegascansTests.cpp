#include "Megascans.h"
#include "TestRunner.h"

TEST(a_megascans_plant_folder_reads_as_variants_in_lods_with_its_maps) {
  const MegascansAsset a = readMegascansFiles({
      "Grass_Clumps_rbdoo_Mid_2K_BaseColor.jpg", "Grass_Clumps_rbdoo_Mid_2K_Billboard_BaseColor.jpg",
      "Grass_Clumps_rbdoo_Mid_2K_Billboard_Opacity.jpg", "Grass_Clumps_rbdoo_Mid_2K_Bump.jpg",
      "Grass_Clumps_rbdoo_Mid_2K_Normal.jpg", "Grass_Clumps_rbdoo_Mid_2K_Opacity.jpg",
      "Grass_Clumps_rbdoo_Mid_2K_Roughness.jpg", "Grass_Clumps_rbdoo_Mid_2K_Translucency.jpg",
      "Grass_Clumps_rbdoo_Mid_rbdoo_VarB_LOD1.fbx", "Grass_Clumps_rbdoo_Mid_rbdoo_VarA_LOD2.fbx",
      "Grass_Clumps_rbdoo_Mid_rbdoo_VarA_LOD0.fbx", "Grass_Clumps_rbdoo_Mid_rbdoo_VarB_LOD0.fbx",
      "Grass_Clumps_rbdoo_Mid_rbdoo_VarA_LOD1.fbx", "rbdoo.json"});
  CHECK(a.variants.size() == 2);
  CHECK(a.variants[0].size() == 3 && a.variants[0][0] == "Grass_Clumps_rbdoo_Mid_rbdoo_VarA_LOD0.fbx");
  CHECK(a.variants[0][2] == "Grass_Clumps_rbdoo_Mid_rbdoo_VarA_LOD2.fbx");
  CHECK(a.variants[1].size() == 2 && a.variants[1][1] == "Grass_Clumps_rbdoo_Mid_rbdoo_VarB_LOD1.fbx");
  CHECK(a.maps.albedo == "Grass_Clumps_rbdoo_Mid_2K_BaseColor.jpg");
  CHECK(a.maps.opacity == "Grass_Clumps_rbdoo_Mid_2K_Opacity.jpg");
  CHECK(a.maps.normal == "Grass_Clumps_rbdoo_Mid_2K_Normal.jpg");
  CHECK(a.maps.roughness == "Grass_Clumps_rbdoo_Mid_2K_Roughness.jpg");
  CHECK(a.maps.translucency == "Grass_Clumps_rbdoo_Mid_2K_Translucency.jpg");
  CHECK(a.maps.ao.empty()); // none shipped
  CHECK(a.billboard.albedo == "Grass_Clumps_rbdoo_Mid_2K_Billboard_BaseColor.jpg");
  CHECK(a.billboard.opacity == "Grass_Clumps_rbdoo_Mid_2K_Billboard_Opacity.jpg");
  CHECK(a.foliage());
}

TEST(a_megascans_object_or_surface_folder_reads_as_one_mesh_or_none) {
  const MegascansAsset wall = readMegascansFiles(
      {"Castle_Wall_sebgB_Mid.fbx", "Castle_Wall_sebgB_Mid_2K_AO.jpg", "Castle_Wall_sebgB_Mid_2K_BaseColor.jpg",
       "Castle_Wall_sebgB_Mid_2K_Displacement.jpg", "Castle_Wall_sebgB_Mid_2K_Gloss.jpg",
       "Castle_Wall_sebgB_Mid_2K_Normal.jpg", "Castle_Wall_sebgB_Mid_2K_Roughness.jpg", "sebgb.json"});
  CHECK(wall.variants.size() == 1 && wall.variants[0].size() == 1);
  CHECK(wall.variants[0][0] == "Castle_Wall_sebgB_Mid.fbx");
  CHECK(wall.maps.ao == "Castle_Wall_sebgB_Mid_2K_AO.jpg");
  CHECK(wall.maps.displacement == "Castle_Wall_sebgB_Mid_2K_Displacement.jpg");
  CHECK(!wall.foliage());
  const MegascansAsset floor = readMegascansFiles(
      {"Cobblestone_Floor_thsnbf3k_2K_BaseColor.jpg", "Cobblestone_Floor_thsnbf3k_2K_Normal.jpg",
       "Cobblestone_Floor_thsnbf3k_2K_Roughness.jpg", "Cobblestone_Floor_thsnbf3k_2K_AO.jpg"});
  CHECK(floor.variants.empty());
  CHECK(floor.maps.albedo == "Cobblestone_Floor_thsnbf3k_2K_BaseColor.jpg");
  CHECK(megascansVariant('A') == 0 && megascansVariant('c') == 2 && megascansVariant('?') == 0);
}

TEST(a_poly_haven_texture_folder_reads_the_same_way) {
  const MegascansAsset floor = readMegascansFiles(
      {"forest_leaves_02_diffuse_2k.jpg", "forest_leaves_02_nor_gl_2k.jpg", "forest_leaves_02_arm_2k.jpg"});
  CHECK(floor.maps.albedo == "forest_leaves_02_diffuse_2k.jpg");
  CHECK(floor.maps.normal == "forest_leaves_02_nor_gl_2k.jpg");
  CHECK(floor.maps.arm == "forest_leaves_02_arm_2k.jpg");
  const MegascansAsset rock = readMegascansFiles(
      {"rock_face_diff_2k.jpg", "rock_face_nor_gl_2k.jpg", "rock_face_rough_2k.jpg", "rock_face_nor_dx_2k.jpg"});
  CHECK(rock.maps.albedo == "rock_face_diff_2k.jpg");
  CHECK(rock.maps.normal == "rock_face_nor_gl_2k.jpg"); // the OpenGL one, not DirectX
  CHECK(rock.maps.roughness == "rock_face_rough_2k.jpg");
}
