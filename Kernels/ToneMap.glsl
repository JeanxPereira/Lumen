// A high dynamic range film's R'G'B' as a standard display's: Source/Video/ToneMap.cpp per pixel, with its numbers.

struct ToneMap
{
    uint transfer;   // 0 standard, 1 PQ, 2 HLG
    uint primaries;  // 0 BT.2020, 1 P3, 2 BT.709
    float low, high;
    float black, white;
    float mixture;
    float gamma;
    float peak;
};

vec3 NitsOf(vec3 pq)
{
    const vec3 e = pow(max(pq, vec3(0.0)), vec3(1.0 / 78.84375));
    return 10000.0 * pow(max(e - 0.8359375, vec3(0.0)) / (18.8515625 - 18.6875 * e), vec3(1.0 / 0.1593017578125));
}

float PqOf(float nits)
{
    const float y = pow(max(nits, 0.0) / 10000.0, 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375);
}

float HlgLight(float code) { return code > 0.5 ? (exp((code - 0.55991073) / 0.17883277) + 0.28466892) / 12.0 : code * code / 3.0; }

vec3 ToP3(vec3 c, uint primaries)
{
    if (primaries == 0u)
        return vec3(dot(c, vec3(1.34357822, -0.282179683, -0.0613985807)), dot(c, vec3(-0.0652974471, 1.0757879, -0.0104904603)),
                    dot(c, vec3(0.00282179005, -0.0195984896, 1.01677668)));
    if (primaries == 2u)
        return vec3(dot(c, vec3(0.822461963, 0.177538037, 0.0)), dot(c, vec3(0.0331941992, 0.966805816, 0.0)), dot(c, vec3(0.0170826297, 0.0723974407, 0.910519958)));
    return c;
}

vec3 Toned(vec3 code, ToneMap map)
{
    const vec3 kLumaP3 = vec3(0.228974566, 0.691738546, 0.0792869106);
    code = clamp(code, 0.0, 1.0);
    vec3 light;
    float scale;
    if (map.transfer == 2u) {
        light = ToP3(vec3(HlgLight(code.r), HlgLight(code.g), HlgLight(code.b)), map.primaries);
        const vec3 weights = map.primaries == 0u ? vec3(0.2627002, 0.677998066, 0.0593017153) : map.primaries == 2u ? vec3(0.212639004, 0.715168655, 0.0721923187) : kLumaP3;
        scale = pow(max(abs(dot(weights, light)), 1e-9), map.gamma - 1.0);
    } else {
        light = ToP3(NitsOf(code), map.primaries);
        const float luma = dot(kLumaP3, light), largest = max(light.r, max(light.g, light.b));
        const float y = clamp(luma / 10000.0, 0.0, 1.0);
        const float nits = max(abs(mix(largest, luma, map.mixture + (1.0 - map.mixture) * y * y)), 1e-6);
        const float t = clamp((PqOf(nits) - map.low) / (map.high - map.low), 0.0, 1.0), s = 1.0 - t;
        const float curve = t * (s * s * s * s * 5.0 * 0.185959369 + t * (s * s * s * 10.0 * 0.752284944 + t * (s * s * 10.0 * 0.788660884 + t * (s * 5.0 + t))));
        scale = NitsOf(vec3(map.black + (map.white - map.black) * curve)).x / nits / map.peak;
    }
    const vec3 shown = vec3(dot(light, vec3(1.22494018, -0.224940181, 0.0)), dot(light, vec3(-0.0420569517, 1.04205692, 0.0)),
                            dot(light, vec3(-0.0196375493, -0.0786360502, 1.09827363)));
    return pow(clamp(shown * scale, 0.0, 1.0), vec3(1.0 / 2.2));
}
