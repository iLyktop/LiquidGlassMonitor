#pragma once

// HLSL Vertex & Pixel Shaders for Real-Time iOS-style Liquid Glass Refraction
// v2.0: Fixes rectangular dark background shadow artifact by removing wide exponential tail
//       and adding optional tightly-bounded Gaussian contact shadow + refined dark-glass lift.

static const char* LIQUID_GLASS_HLSL = R"(
cbuffer GlassParams : register(b0) {
    float2 uCanvasSize;     // Full padded window size in pixels
    float2 uGlassSize;      // Glass body size in pixels
    float2 uGlassCenter;    // Glass center inside canvas (pixels)
    float  uRadius;         // Corner radius (pixels)
    float  uDpi;            // DPI scale

    float  uStrength;       // Refraction strength (0..120)
    float  uTransparency;   // 0=frosted, 1=clear
    float  uTime;           // Seconds
    float  uIsDark;         // 0..1 smooth adaptive darkness

    float2 uMouse;          // Mouse pos in glass-local coords (pixels)
    float  uHover;          // 0..1
    float  uPress;          // 0..1

    float2 uRipplePos;      // Ripple origin in glass-local coords
    float  uRippleRadius;   // Ripple radius in pixels
    float  uRippleAlpha;    // 0..1

    float2 uScale;          // Jelly scaleX, scaleY
    float2 uSkew;           // Jelly skewX, skewY (radians)

    float2 uOffset;         // Jelly offsetX, offsetY (pixels)
    float2 uTexSize;        // Backdrop texture size (matches uCanvasSize)

    float  uEnableShadow;   // 0 = crystal clean zero shadow, 1 = tight soft Gaussian contact shadow
    float  uPad0;
    float  uPad1;
    float  uPad2;
};

Texture2D uBackdrop : register(t0);
SamplerState uSampler : register(s0);

struct VSOut {
    float4 pos : SV_POSITION;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    VSOut o;
    float2 p = float2((id << 1) & 2, id & 2);
    o.uv = p;
    o.pos = float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
    return o;
}

float lg_sstep(float e0, float e1, float x) {
    float t = clamp((x - e0) / (e1 - e0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

float lg_sdb(float2 p, float2 b, float r) {
    float2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float lg_ph(float z) {
    return 1.0 / (1.0 + exp(-1.702 * clamp(z, -12.0, 12.0)));
}

float3 lg_sat(float3 c, float s) {
    float l = dot(c, float3(0.213, 0.715, 0.072));
    return clamp(lerp(float3(l, l, l), c, s), 0.0, 1.0);
}

float lg_ins(float2 q, float2 h, float rd, float2 o, float sp, float sg, float al) {
    return al * lg_ph(lg_sdb(q - o, h - 1.0 - sp, max(rd - 1.0 - sp, 0.0)) / max(sg, 0.001));
}

float3 SampleBackdrop(float2 px) {
    float2 uv = clamp(px / max(uTexSize, float2(1.0, 1.0)), float2(0.001, 0.001), float2(0.999, 0.999));
    return uBackdrop.Sample(uSampler, uv).rgb;
}

float4 PSMain(VSOut inp) : SV_TARGET {
    float2 canvasPx = inp.uv * uCanvasSize;

    // Apply inverse soft-body jelly transform around glass center
    float2 rel = canvasPx - (uGlassCenter + uOffset);
    float2 unskewed;
    unskewed.x = rel.x - rel.y * uSkew.x;
    unskewed.y = rel.y - rel.x * uSkew.y;
    float2 q = unskewed / max(uScale, float2(0.2, 0.2));

    float2 h = uGlassSize * 0.5;
    float2 c = q + h;
    float minDim = min(uGlassSize.x, uGlassSize.y);
    float rd = clamp(uRadius, 1.0, min(h.x, h.y));
    float sd = lg_sdb(q, h, rd);

    float dpi = max(uDpi, 1.0);
    float cov = clamp(0.5 - sd * dpi, 0.0, 1.0);

    // Optional tight Gaussian contact shadow: strictly zero beyond 16px (never bleeds to window edge!)
    float shadowAlpha = 0.0;
    if (uEnableShadow > 0.5) {
        float2 sq = q - float2(0.0, 3.0 * dpi);
        float sdShadow = lg_sdb(sq, h, rd);
        float d = max(sdShadow, 0.0);
        float maxRange = 16.0 * dpi;
        if (d < maxRange) {
            float fade = lg_sstep(maxRange, 0.0, d);
            float sigma = 5.5 * dpi;
            shadowAlpha = exp(-(d * d) / (2.0 * sigma * sigma)) * fade * 0.16 * (1.0 - cov);
        }
    }

    if (cov <= 0.001) {
        if (shadowAlpha <= 0.002) return float4(0.0, 0.0, 0.0, 0.0);
        return float4(0.0, 0.0, 0.0, shadowAlpha);
    }

    // Surface normal & optical bevel normal
    float2 a = abs(q) - h + rd;
    float2 n = (a.x > 0.0 || a.y > 0.0)
        ? sign(q) * normalize(max(a, 0.0) + 1e-5)
        : (a.x > a.y ? float2(sign(q.x), 0.0) : float2(0.0, sign(q.y)));

    float bzMax = max(1.0, minDim * 0.48);
    float bzMin = min(11.0 * dpi, bzMax);
    float bz = clamp(max(rd * 1.15, minDim * 0.42), bzMin, bzMax);

    float rdOpt = min(max(rd, bz), min(h.x, h.y));
    float2 aOpt = abs(q) - h + rdOpt;
    float2 nOpt = (aOpt.x > 0.0 || aOpt.y > 0.0)
        ? sign(q) * normalize(max(aOpt, 0.0) + 1e-5)
        : (aOpt.x > aOpt.y ? float2(sign(q.x), 0.0) : float2(0.0, sign(q.y)));

    float u = clamp(-sd / bz, 0.0, 1.0);
    float invU = 1.0 - u;
    float mg = 1.0 - sqrt(max(0.0, 1.0 - invU * invU));

    float2 dirN = q / max(length(q), 0.001);
    float dirPhase = dirN.x * 2.4 + dirN.y * 1.9;
    float fluidWave = (sin(dirPhase * 2.2 + uTime * 1.35) * 0.055 + cos(q.x * 0.022 - q.y * 0.026 + uTime * 0.95) * 0.035) * invU;

    float2 rippleDisp = float2(0.0, 0.0);
    float rippleSpec = 0.0;
    if (uRippleAlpha > 0.002) {
        float2 rp = c - uRipplePos;
        float rDist = length(rp) + 0.001;
        float ring = exp(-pow((rDist - uRippleRadius) / (20.0 * dpi), 2.0)) * uRippleAlpha;
        rippleDisp = (rp / rDist) * ring * (9.0 + uStrength * 0.14) * dpi;
        rippleSpec = ring * 0.30;
    }

    float maxInwardCap = bz * 0.72;
    float rawMag = mg * uStrength * 0.50 * dpi;
    float dispMag = maxInwardCap * (rawMag / (rawMag + maxInwardCap * 0.62 + 0.001));
    float2 offset = -nOpt * dispMag * (1.0 + fluidWave) + rippleDisp;

    float disp = 0.046 * clamp(uStrength / 72.0, 0.0, 1.8) * (0.55 + 0.85 * mg);
    float rawFrost = 1.0 - clamp(uTransparency, 0.0, 1.0);
    float frost = pow(rawFrost, 1.65);

    float2 pG = canvasPx + offset;
    float3 col;
    if (disp > 0.002) {
        float2 pR = canvasPx + offset * (1.0 + disp);
        float2 pB = canvasPx + offset * (1.0 - disp);
        col = float3(
            SampleBackdrop(pR).r,
            SampleBackdrop(pG).g,
            SampleBackdrop(pB).b
        );
    } else {
        col = SampleBackdrop(pG);
    }

    if (frost > 0.006) {
        float blurR = (frost * frost * 9.5 + frost * 1.1) * dpi;
        float2 b1 = float2(blurR, blurR * 0.5);
        float2 b2 = float2(-blurR * 0.5, blurR);
        float3 blurCol = 0.25 * (
            SampleBackdrop(pG + b1) +
            SampleBackdrop(pG - b1) +
            SampleBackdrop(pG + b2) +
            SampleBackdrop(pG - b2)
        );
        col = lerp(col, blurCol, clamp(frost * 0.95, 0.0, 0.92));
    }

    float satBoost = lerp(1.18, 1.48, uTransparency);
    float brightLift = lerp(1.02, 1.06, uTransparency);
    col = clamp(lg_sat(col, satBoost) * brightLift, 0.0, 1.0);

    // Refined adaptive glass tint: slight frosted lift on pitch-black backgrounds so glass separates cleanly
    float3 darkTint = float3(0.10, 0.14, 0.24);
    float3 lightTint = float3(0.96, 0.98, 1.00);
    float3 baseTint = lerp(lightTint, darkTint, uIsDark);
    float minDarkAlpha = lerp(0.05, 0.14, uIsDark);
    float baseAlpha = lerp(0.36, minDarkAlpha, clamp(uTransparency * 1.02, 0.0, 1.0));
    col = lerp(col, baseTint, baseAlpha);

    // Specular highlights & shimmering liquid rim
    float bevelMask = pow(1.0 - u, 1.50);
    float rimScale = clamp(minDim / (96.0 * dpi), 0.30, 1.0);
    float mouseBoost = 0.04 + 0.18 * uHover + 0.14 * uPress;
    float mouseRadius = max(100.0 * dpi, minDim * 1.05);
    float mouseGlow = mouseBoost * pow(1.0 - clamp(length(c - uMouse) / mouseRadius, 0.0, 1.0), 1.8);
    float topGlow = (0.06 + 0.025 * uTransparency) * (1.0 - clamp(length((c - float2(h.x, 0.0)) / (max(uGlassSize, float2(1.0, 1.0)) * float2(1.10, 0.28))) / 0.48, 0.0, 1.0));

    float A = 1.0 - (1.0 - mouseGlow) * (1.0 - topGlow);

    float tEdge = lg_sstep(-0.05, 0.05, abs(n.y) - abs(n.x));
    float shimmer = 0.13 * pow(0.5 + 0.5 * sin(dirPhase * 1.6 - uTime * 1.15), 3.0);
    float borderWeight = lerp(0.34, n.y < 0.0 ? 0.84 : 0.16, tEdge) + shimmer + 0.18 * uHover;
    float borderMask = clamp((sd + 1.25 * dpi) * dpi + 0.5, 0.0, 1.0);
    A = 1.0 - (1.0 - A) * (1.0 - clamp(borderWeight, 0.0, 0.95) * borderMask);

    float ip = clamp((-1.0 * dpi - sd) * dpi + 0.5, 0.0, 1.0);
    if (ip > 0.001) {
        float innerStrength = lerp(0.42, 0.72, uTransparency);
        float sTop = 6.5 * rimScale * dpi;
        float sBot = 5.5 * rimScale * dpi;
        A = 1.0 - (1.0 - A)
            * (1.0 - ip * lg_ins(q, h, rd, float2(1.0, 1.0) * dpi, 0.0, 0.5 * dpi, 0.48 * innerStrength))
            * (1.0 - ip * lg_ins(q, h, rd, float2(-1.0, -1.0) * dpi, 0.0, 0.5 * dpi, 0.12 * innerStrength))
            * (1.0 - ip * bevelMask * lg_ins(q, h, rd, float2(0.0, sTop), -sTop * 0.75, max(sTop * 0.85, 1.5), 0.24 * innerStrength))
            * (1.0 - ip * bevelMask * lg_ins(q, h, rd, float2(0.0, -sBot), -sBot * 0.75, max(sBot * 0.85, 1.5), 0.14 * innerStrength));
    }

    A = clamp(A + rippleSpec * 1.15, 0.0, 0.94);

    float3 specDark = lerp(float3(1.0, 1.0, 1.0), float3(0.84, 0.93, 1.0), 0.28 * (1.0 - u));
    float3 specColor = lerp(float3(1.0, 1.0, 1.0), specDark, uIsDark);
    float specScale = lerp(0.56, 0.86, uIsDark);
    col = lerp(col, specColor, A * specScale);

    float lightRim = (1.0 - uIsDark) * borderMask * 0.18;
    col = lerp(col, float3(0.15, 0.20, 0.30), lightRim);

    float outAlpha = cov + shadowAlpha;
    float3 premul = col * cov;
    return float4(premul, clamp(outAlpha, 0.0, 1.0));
}
)";
