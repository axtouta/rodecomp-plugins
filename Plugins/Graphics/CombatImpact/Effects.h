#pragma once

namespace impact {
  constexpr char kDistortion[] = R"(
texture SceneTexture;
sampler Scene { Texture = SceneTexture; AddressU = CLAMP; AddressV = CLAMP; MinFilter = LINEAR; MagFilter = LINEAR; MipFilter = POINT; };
struct Varying { float4 position : SV_Position; float4 coords : TEXCOORD0; float4 params : TEXCOORD1; };
Varying VS(float4 coords : TEXCOORD0, float4 params : TEXCOORD1) {
  Varying o;
  o.position = float4(coords.xy * float2(2.0,-2.0) + float2(-1.0,1.0), 0.0, 1.0);
  o.coords = coords;
  o.params = params;
  return o;
}
float4 PS(Varying i) : SV_Target {
  float2 p = i.coords.zw;
  float r = length(p);
  float phase = i.params.z;
  float2 shift;
  float opacity;
  // Positive strength marks a hit. Two opposite slopes magnify the leading edge and
  // compress the trailing edge. Only blend the annulus so nearby waves can overlap.
  if (i.params.w > 0.0) {
    float d = (r - phase) * 4.5;
    float inside = saturate(1.0 - d*d);
    // As for the haze: the bend fades, not the bent copy.
    opacity = saturate(4.0 * inside) * saturate(4.0 * (1.0 - r));
    shift = p * (d * inside * (1.0 - phase) * i.params.w / max(0.01, r));
  } else {
    // The bend itself fades out towards the edge. Fading a copy bent all over instead would show everything twice.
    float inside = saturate(1.0 - r*r);
    opacity = saturate(4.0 * inside);
    float wave = sin(14.0*p.y + phase + 2.0*sin(p.x*7.0 + phase*0.4));
    shift = float2(wave, 0.45*cos(p.x*12.0 - phase*0.7)) * (inside * -i.params.w);
  }
  if (opacity < 0.005) discard;
  return float4(tex2Dlod(Scene, float4(i.coords.xy + i.params.xy*shift, 0.0, 0.0)).rgb, opacity);
}
technique DistortionEffects {
  pass { VertexShader = VS; PixelShader = PS; BlendEnable = true; SrcBlend = SRCALPHA; DestBlend = INVSRCALPHA; RenderTargetWriteMask = 7; }
}
)";

  constexpr char kSparks[] = R"(
struct Varying { float4 position : SV_Position; float2 p : TEXCOORD0; float4 tint : TEXCOORD1; };
Varying VS(float4 coords : TEXCOORD0, float4 tint : TEXCOORD1) {
  Varying o;
  o.position = float4(coords.xy * float2(2.0,-2.0) + float2(-1.0,1.0), 0.0, 1.0);
  o.p = coords.zw;
  o.tint = tint;
  return o;
}
float4 PS(Varying i) : SV_Target {
  float f = saturate(1.0 - abs(i.p.x) - abs(i.p.y));
  float amount = saturate(1.6 * f * i.tint.w);
  // Covers what is behind as much as it shines: light alone turns white and vanishes on pale ground.
  return float4((i.tint.rgb + f*f*0.6) * amount, amount * 0.85);
}
technique Sparks {
  pass { VertexShader = VS; PixelShader = PS; BlendEnable = true; SrcBlend = ONE; DestBlend = INVSRCALPHA; RenderTargetWriteMask = 7; }
}
)";
}
