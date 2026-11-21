// Generated ground's four layers (step F5), shared by shader.frag and
// shader_gpu.frag: forest floor, moss, rock, dirt. Each is sampled in world
// space at its own size (metres a repeat), the vertex colour holds how much
// of layers 1 to 3 there is (layer 0 the rest), and they're blended by
// height: the texture's ambient occlusion stands in for it, so the
// needles settle into the gaps between stones instead of a soft smear
// (the "height lerp" blend). A slow brightness drift over tens of metres
// breaks up the repeats. Needs scene.terrainAlbedo/Normal/Arm/Scale and
// textures[] declared before it's included.

float terrainHash(vec2 p) {
    return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float terrainNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(terrainHash(i), terrainHash(i + vec2(1.0, 0.0)), u.x),
               mix(terrainHash(i + vec2(0.0, 1.0)), terrainHash(i + vec2(1.0, 1.0)), u.x), u.y);
}

struct TerrainSample {
    vec3 albedo;   // sRGB-encoded, like a texture read
    vec3 normalTS; // tangent space, -1 to 1
    float roughness;
    float ao;
};

TerrainSample sampleTerrain(vec3 worldPos, vec3 amounts) {
    vec4 w = vec4(max(1.0 - amounts.r - amounts.g - amounts.b, 0.0), amounts);
    vec3 albedo[4];
    vec3 normalTS[4];
    vec3 arm[4];
    for (int i = 0; i < 4; ++i) {
        vec2 uv = worldPos.xz / max(scene.terrainScale[i], 0.01);
        albedo[i] = texture(textures[nonuniformEXT(scene.terrainAlbedo[i])], uv).rgb;
        normalTS[i] = texture(textures[nonuniformEXT(scene.terrainNormal[i])], uv).rgb * 2.0 - 1.0;
        arm[i] = texture(textures[nonuniformEXT(scene.terrainArm[i])], uv).rgb;
    }
    // Height lerp: each layer's amount plus its height; only those within
    // `depth` of the highest show, the highest most.
    const float depth = 0.2;
    vec4 h = w + vec4(arm[0].r, arm[1].r, arm[2].r, arm[3].r) * step(0.001, w);
    float top = max(max(h.x, h.y), max(h.z, h.w)) - depth;
    vec4 b = max(h - top, 0.0) * step(0.001, w);
    b /= max(b.x + b.y + b.z + b.w, 1e-4);

    TerrainSample s;
    s.albedo = albedo[0] * b.x + albedo[1] * b.y + albedo[2] * b.z + albedo[3] * b.w;
    s.normalTS = normalize(normalTS[0] * b.x + normalTS[1] * b.y + normalTS[2] * b.z + normalTS[3] * b.w);
    vec3 a = arm[0] * b.x + arm[1] * b.y + arm[2] * b.z + arm[3] * b.w;
    s.ao = a.r;
    s.roughness = a.g;
    float macro = mix(0.8, 1.12, terrainNoise(worldPos.xz / 23.0)) *
                  mix(0.92, 1.06, terrainNoise(worldPos.xz / 5.3 + 17.0));
    s.albedo *= macro;
    return s;
}
