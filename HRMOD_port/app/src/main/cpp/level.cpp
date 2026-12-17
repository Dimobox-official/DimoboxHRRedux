// HR Redux Mobile — уровень. Автор: dimobox
// .rhm:     'RHM ' u32 ver u32 hash u32 0 | вершины по 32 байта | u16 индексы
//           вершина: f32 pos[3], u32 tangent, u8 color[4], u32 normal(10:10:10), f16 uv[2], u32 pad
// .metabin: u32 indexCount, vertexCount, subCount @0x1C; sub: u32 len, name, f32 bbox[6], u32 vStart, iStart, triCount, vRemain, i32 parent
#include "level.h"
#include "dds.h"
#include <algorithm>
#include <set>
#include <sstream>
#include <chrono>
#include <tuple>
#include <cmath>
#include <cstring>
#include <android/log.h>
#include "upscale_diffuse.inc"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "HRMobile", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "HRMobile", __VA_ARGS__)

static const char* VS = R"(#version 300 es
layout(location=0) in vec3 aPos;
layout(location=1) in vec4 aCol;
layout(location=2) in vec4 aNrm;
layout(location=3) in vec2 aUV;
layout(location=4) in vec4 aTan;
uniform mat4 uVP, uModel;
uniform vec3 uCam;
out vec2 vUV; out vec3 vN; out vec3 vW; out vec4 vT;
void main(){
  vec4 w = uModel * vec4(aPos,1.0);
  gl_Position = uVP * w;
  vUV = aUV; vN = mat3(uModel) * (aNrm.xyz*2.0-1.0);
  vT = vec4(mat3(uModel) * (aTan.xyz*2.0-1.0), aTan.w);
  vW = w.xyz;
})";

// освещение как в движке HR: фон (AmbientColor) + «солнце» с обёрткой 0.5 (SunColor -> SunColor2 на теневой стороне)
// + до 4 источников из lights.layer (затухание AttenuationStart..End, конус FallofAngle/HotSpotAngle, трубки TubeLen)
// + вспышка выстрела, затем цветокоррекция зоны (ImgContrast/ImgGamma/ImgSaturation)
const char* HR_LIGHT_GLSL = R"(
uniform vec4 uL0[4];    // позиция, AttenuationEnd
uniform vec4 uL1[4];    // цвет*интенсивность, AttenuationStart
uniform vec4 uL2[4];    // направление луча, cos(внешний полуугол)
uniform vec4 uL3[4];    // ось трубки, половина длины
uniform vec4 uL4[4];    // cos(внутренний полуугол), тип
uniform vec3 uAmb, uSun, uSun2, uSunDir, uImg, uSatC;   // uImg: контраст, гамма, насыщенность
uniform vec4 uFl0[4], uFl1[4], uFl2[4];
uniform vec3 uOrigin;                             // сдвиг координат шейдера к миру (оружие рисуется от глаза)
uniform float uLit;     // 0 — старое простое освещение (меню, уровни без зоны)
uniform vec4 uGains;   // fallback ambient/sun, material emission and specular intensity
uniform highp sampler2DShadow uSunSh;   // тень солнца (юнит 7), uSunVP — мир -> карта, uShOn — есть ли карта
uniform highp mat4 uSunVP;
uniform float uShOn;
float hrSunShadow(vec3 P) {
  if (uShOn < 0.5) return 1.0;
  vec4 s = uSunVP * vec4(P, 1.0);
  vec3 c = s.xyz * 0.5 + 0.5;
  if (any(lessThan(c, vec3(0.0))) || any(greaterThan(c, vec3(1.0)))) return 1.0;
  float o = 1.0 / float(textureSize(uSunSh, 0).x);
  c.z -= 0.0015;
  float sh = texture(uSunSh, c + vec3(-o, -o, 0.0)) + texture(uSunSh, c + vec3(o, -o, 0.0))
           + texture(uSunSh, c + vec3(-o, o, 0.0)) + texture(uSunSh, c + vec3(o, o, 0.0));
  // к краю карты тень гаснет — без резкой границы
  vec2 e = min(c.xy, 1.0 - c.xy);
  return mix(1.0, sh * 0.25, clamp(min(e.x, e.y) * 20.0, 0.0, 1.0));
}
// блики по Блинну-Фонгу: gSpecK — сила (карта _s), gSpecP — степень (глянец), gView — направление на камеру
float gSpecK = 0.0; float gSpecP = 32.0; vec3 gView = vec3(0.0, 0.0, 1.0);
vec3 gEmis = vec3(0.0);   // свечение + френель (opaque.hlsl): к свету до тонового плеча
vec3 gEnv = vec3(0.0);    // отражение куба * маска: как блик, умножается на освещённость (opaque.hlsl)
float gUnlit = 0.0;
// блик считается в половинной точности (mediump): на мобильных GPU вдвое дешевле, на вид без разницы
// pow(nh, P) ~ exp2(P * 1.4427 * (nh - 1)) — для глянца P >= 6 ошибка незаметна, а log2 не нужен
float hrSpec(vec3 n, vec3 L) {
  vec3 H = normalize(L + gView);
  float nh = clamp(dot(n, H), 0.0, 1.0);
  return exp2(gSpecP * 1.4427 * (nh - 1.0)) * (gSpecP + 8.0) * 0.04 * step(0.0, dot(n, L));
}
// блики и рельеф только вблизи: дальше ~40 м их не видно, а пикселей там больше всего (улица)
const float HR_SPEC_NEAR = 26.0, HR_SPEC_FAR = 40.0;
vec3 hrLight(vec3 albedo, vec3 n, vec3 P) {
  P += uOrigin;   // dynamic lights and fallback lighting use world coordinates too
  if (uLit < 0.5) {
    vec3 L = normalize(vec3(0.35,0.25,0.9));
    vec3 base = albedo * ((0.30 + 0.35*(0.5 + 0.5*n.z))*uGains.x + 0.55*max(dot(n,L),0.0)*uGains.y);
    vec3 dyn = vec3(0.0);
    for (int i = 0; i < 4; i++) {
      if (uFl0[i].w <= 0.0) continue;
      vec3 Lv = uFl0[i].xyz - P; float d = length(Lv);
      float att = clamp(1.0 - d / uFl0[i].w, 0.0, 1.0);
      if (uFl2[i].w > 0.0) att *= smoothstep(uFl2[i].w, min(1.0, uFl2[i].w + 0.12), dot(-Lv / max(d, 1e-3), normalize(uFl2[i].xyz)));
      dyn += uFl1[i].rgb * att * att * clamp((dot(n, Lv / max(d, 1e-3)) + 0.5) / 1.5, 0.0, 1.0);
    }
    return base + dyn / (1.0 + dyn * 0.8);
  }
  float ws = clamp((dot(n, uSunDir) + 0.5) / 1.5, 0.0, 1.0);
  float sunV = hrSunShadow(P + n * 0.08);   // сдвиг по нормали — без «прыщей» на освещённых гранях
  vec3 sunC = uSun * sunV;
  vec3 acc = uAmb + mix(uSun2, sunC, ws);
  // блик один на все источники: направления складываются с весом по яркости, затем один расчёт Блинна-Фонга
  // (вместо отдельного на солнце, окружение и каждую лампу — в 4-6 раз дешевле)
  // без ветвлений по пикселю: накопление дешёвое, а ветка по значению из текстуры на мобильных GPU дороже
  vec3 sk = uAmb * 1.4 + sunC * 0.3;   // отблеск окружения сверху (в оригинале — куб окружения)
  vec3 sdir = uSunDir * dot(sunC, vec3(0.15)) + vec3(0.2398, 0.1439, 0.9600) * dot(sk, vec3(0.333));
  vec3 scol = sunC * 0.5 + sk;
  for (int i = 0; i < 4; i++) {
    vec3 col = uL1[i].rgb;
    if (col.r + col.g + col.b <= 0.0) continue;
    vec3 lp = uL0[i].xyz;
    if (uL3[i].w > 0.0) {
      float t = clamp(dot(P - lp, uL3[i].xyz), -uL3[i].w, uL3[i].w);
      lp += uL3[i].xyz * t;
    }
    vec3 Lv = lp - P; float d = length(Lv); vec3 L = Lv / max(d, 1e-3);
    float att = clamp((uL0[i].w - d) / max(uL0[i].w - uL1[i].w, 0.01), 0.0, 1.0);
    att *= att;
    if (uL4[i].y > 0.5 && (uL4[i].y < 1.5 || uL4[i].y > 2.5))
      att *= smoothstep(uL2[i].w, uL4[i].x, dot(-L, uL2[i].xyz));
    acc += col * 1.45 * att * clamp((dot(n, L) + 0.5) / 1.5, 0.0, 1.0);   // в оригинале лампы ярче (HDR)
    vec3 c2 = col * (1.45 * att); scol += c2; sdir += L * dot(c2, vec3(0.333));
  }
  vec3 dacc = vec3(0.0);   // динамический свет (вспышка выстрела, снаряды, взрывы) — отдельно, с насыщением
  for (int i = 0; i < 4; i++) {
    if (uFl0[i].w <= 0.0) continue;
    vec3 Lv = uFl0[i].xyz - P; float d = length(Lv);
    float att = clamp(1.0 - d / uFl0[i].w, 0.0, 1.0);
    if (uFl2[i].w > 0.0) att *= smoothstep(uFl2[i].w, min(1.0, uFl2[i].w + 0.12), dot(-Lv / max(d, 1e-3), normalize(uFl2[i].xyz)));
    dacc += uFl1[i].rgb * att * att * clamp((dot(n, Lv / max(d, 1e-3)) + 0.5) / 1.5, 0.0, 1.0);
    vec3 f2 = uFl1[i].rgb * (att * att * 0.3); scol += f2;   // блик от вспышки вплотную — пятно во всю стену sdir += Lv * (dot(f2, vec3(0.333)) / max(d, 1e-3));
  }
  // вплотную к стволу вспышка давала x1.6 и выжигала поверхность в ровный цвет без текстуры — мягкий предел
  acc += dacc / (1.0 + dacc * 0.8);
  vec3 sacc = vec3(0.0);
  if (uHasN > 0.5 && uGains.w > 0.0) sacc = scol * hrSpec(n, sdir * inversesqrt(max(dot(sdir, sdir), 1e-8)));   // uniform — ветка общая на весь вызов
  vec3 lit = mix(albedo * acc + sacc * (gSpecK * uGains.w) + gEnv * acc, albedo, gUnlit) + gEmis * uGains.z;
  lit = lit * 1.3 + albedo * 0.025;   // экспозиция: на скриншотах оригинала сцена светлее (HDR + bloom)
  // HDR оригинала: лампа Intensity 3 вплотную (внутри AttenuationStart) не выжигает текстуру в белое —
  // мягкое плечо по самому яркому каналу (оттенок сохраняется), до 0.62 без изменений, предел 1.0
  { float m = max(lit.r, max(lit.g, lit.b));
    if (m > 0.62) { float e = m - 0.62; lit *= (0.62 + e / (1.0 + e / 0.38)) / m; } }
  // цветокоррекция зоны — та же формула, что pptonemapping в постобработке (VR и экран без свечения выглядят как ПК):
  // pow(2c, контраст) * 0.5^гамма, насыщенность к ImgSaturationColor
  lit = clamp(pow(max(lit, 0.0) * 2.0, vec3(uImg.x)) * pow(0.5, uImg.y), 0.0, 1.0);
  return mix(uSatC * dot(lit, vec3(0.299, 0.587, 0.114)), lit, uImg.z);
}
)";

void LightUniforms::init(GLuint prog) {
    for (int i = 0; i < 5; i++) L[i] = glGetUniformLocation(prog, ("uL" + std::to_string(i)).c_str());
    amb = glGetUniformLocation(prog, "uAmb"); sun = glGetUniformLocation(prog, "uSun"); sun2 = glGetUniformLocation(prog, "uSun2");
    sunDir = glGetUniformLocation(prog, "uSunDir"); img = glGetUniformLocation(prog, "uImg"); satC = glGetUniformLocation(prog, "uSatC"); lit = glGetUniformLocation(prog, "uLit");
    fl0 = glGetUniformLocation(prog, "uFl0"); fl1 = glGetUniformLocation(prog, "uFl1"); fl2 = glGetUniformLocation(prog, "uFl2"); origin = glGetUniformLocation(prog, "uOrigin");
    shOn = glGetUniformLocation(prog, "uShOn"); sunVP = glGetUniformLocation(prog, "uSunVP");
    gains = glGetUniformLocation(prog, "uGains");
    // сэмплер тени — на своём юните 7: иначе он делит юнит 0 с обычной текстурой (разные типы сэмплеров -> отказ отрисовки)
    GLint cur = 0; glGetIntegerv(GL_CURRENT_PROGRAM, &cur);
    glUseProgram(prog);
    GLint ss = glGetUniformLocation(prog, "uSunSh"); if (ss >= 0) glUniform1i(ss, 7);
    if (shOn >= 0) glUniform1f(shOn, 0.f);
    glUniform4f(gains,1.f,1.f,1.f,1.f);
    glUseProgram((GLuint)cur);
}

static std::string levelFS() {
    return std::string(R"(#version 300 es
precision highp float;
in vec2 vUV; in vec3 vN; in vec3 vW; in vec4 vT;
uniform sampler2D uTex;
uniform sampler2D uNrm;   // RG — нормаль, B — блик, A — глянец
uniform float uHasN;
uniform float uAlpha;   // порог альфа-теста
uniform float uBlendA;  // 0 — непрозрачный, иначе множитель прозрачности
uniform vec3 uFog; uniform float uFogD, uFogM;
uniform vec3 uCam;
uniform sampler2D uEmT;   // карта свечения (_e)
uniform vec4 uEm;         // fEmissiveMultiplier.rgb, есть карта
uniform vec4 uFres;       // fFresnelColor.rgb, fFresnelPower.x (0 — нет)
uniform vec4 uBaseUV, uEmUV;   // масштаб.xy, прокрутка.zw
uniform vec4 uMatK;       // fSpecularMultiplier, без освещения, маска отражения из карты бликов, USE_ENVMAP_COLORED
uniform float uTime;
uniform samplerCube uEnv; // куб отражения (EnvMap)
uniform vec4 uEnvK;       // fEnvMapMultiplier: сила, смешение нормали, степень; есть куб
uniform samplerCube uWetEnv; // куб уровня, если у материала нет своего
uniform vec4 uWet;           // влажность, рябь, яркость отражения, есть куб уровня
uniform bool uLowWet;
uniform sampler2D uDet, uDetN;   // Detail, DetailNormal
uniform vec4 uDetK;       // есть Detail, есть DetailNormal, fDetailNormalScale, допускает лужи
uniform vec4 uDetUV;      // DetailNormalUVScaleScroll
out vec4 o;
)") + HR_LIGHT_GLSL + R"(
// Координаты в метрах. Одна маска на соседних участках пола, без швов на границах UV.
float wetNoise(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  f = f*f*(3.0 - 2.0*f);
  vec4 h = fract(dot(i, vec2(0.1031, 0.11369)) + vec4(0.0, 0.1031, 0.11369, 0.21679));
  h *= h + 33.33;
  h = fract(h * (h + 19.19));
  return mix(mix(h.x,h.y,f.x), mix(h.z,h.w,f.x), f.y);
}
vec2 wetRipple(vec2 p) {
  vec2 cell = floor(p);
  vec3 seed = fract(cell.xyx * vec3(0.1031,0.1030,0.0973));
  seed += dot(seed, seed.yzx + 33.33);
  seed = fract((seed.xxy + seed.yzz) * seed.zyx);
  float phase = fract(uTime * 1.5 + seed.z);
  vec2 delta = fract(p) - 0.5 - (seed.xy - 0.5) * 0.32;
  float r = length(delta);
  float wave = (r - phase * 0.28) * 18.0;
  float pulse = wave * max(0.0, 1.0 - wave*wave);
  return delta * (pulse * phase * (1.0 - phase) / max(r, 0.008));
}
void main(){
  vec2 uv = vUV * uBaseUV.xy + uBaseUV.zw * uTime;
  vec4 c = texture(uTex, uv);
  if (uAlpha > 0.0 && c.a < uAlpha) discard;
  vec3 n = normalize(vN);
  vec3 n0 = n;
  float dc = length(vW - uCam);
  float envMask = 1.0;
  float waterMask = 0.0;
  if (dc < HR_SPEC_FAR && (uHasN > 0.5 || uDetK.x + uDetK.y > 0.5)) {
    float near = 1.0 - smoothstep(HR_SPEC_NEAR, HR_SPEC_FAR, dc);   // детали гаснут к краю ближней зоны — без скачка
    vec2 duv = vUV * uDetUV.xy + uDetUV.zw * uTime;
    if (uDetK.x > 0.5) c.rgb = clamp(c.rgb + (texture(uDet, duv).rgb - 0.5) * near, 0.0, 1.0);
    vec3 tn = vec3(0.0, 0.0, 1.0);
    vec4 d = vec4(0.5, 0.5, 0.0, 0.35);
    if (uHasN > 0.5) {
      d = texture(uNrm, uv);
      if (uMatK.z > 0.5) envMask = d.a;
      vec2 xy = d.rg * 2.0 - 1.0;
      tn = vec3(xy, sqrt(max(0.0, 1.0 - dot(xy, xy))));
    }
    if (uDetK.y > 0.5) tn = normalize(tn + vec3((texture(uDetN, duv).rg * 2.0 - 1.0) * (uDetK.z * near), 0.0));
    vec3 T = vT.xyz - n * dot(vT.xyz, n);
    float tl = dot(T, T);
    if (tl > 1e-6) {
      T *= inversesqrt(tl);
      vec3 B = cross(n, T) * (vT.w > 0.5 ? 1.0 : -1.0);
      n = normalize(mix(n,T * tn.x + B * tn.y + n * tn.z,near));
    }
    if (uHasN > 0.5) {
    gSpecK = d.b * 1.3 * uMatK.x * (1.0 - smoothstep(HR_SPEC_NEAR, HR_SPEC_FAR, dc));
    gSpecP = 6.0 + d.a * d.a * 90.0;
    gView = normalize(uCam - vW);
    }
  }
  gUnlit = uMatK.y;
  vec3 cubeColor = vec3(0.0);
  if (uEnvK.w > 0.5) {   // EnvReflection: reflect(viewDir, N).xzy — мир Z вверх, куб Y вверх
    // Keep the material's specular mask after tangent-space shading fades out.
    if((dc>=HR_SPEC_FAR || uHasN<0.5) && uMatK.z>0.5) envMask=texture(uNrm,uv).a;
    vec3 ne = normalize(mix(n0, n, uEnvK.y));
    cubeColor = texture(uEnv, reflect(normalize(vW - uCam), ne).xzy).rgb;
    vec3 e = pow(cubeColor, vec3(uEnvK.z)) * uEnvK.x;
    if (uMatK.w > 0.5) e = dot(e, vec3(0.299, 0.587, 0.114)) * c.rgb;
    gEnv = e * envMask * (1.0-smoothstep(55.0,170.0,dc));
  }
  if (uEm.w > 0.5) gEmis = texture(uEmT, vUV * uEmUV.xy + uEmUV.zw * uTime).rgb * uEm.rgb;
  if (uFres.w > 0.0) gEmis += uFres.rgb * pow(1.0 - abs(dot(n, normalize(uCam - vW))), uFres.w);
  if (uLowWet) {
    // Two folded world-space grids form a continuous mask without a texture, hash or time input.
    // Reuse the material lookup above. Only materials without a cube sample the level fallback.
    if (uDetK.w > 0.5 && n0.z > .95 && dc < 18.0 && uCam.z > vW.z &&
        (uEnvK.w > .5 || uWet.w > .5)) {
      vec2 a = fract(mat2(.32,.11,-.17,.23)*vW.xy);
      vec2 b = fract(mat2(.14,-.38,.29,.12)*vW.xy+vec2(.23,.64));
      float basin = dot(a*(1.0-a),vec2(1.34,.86))+dot(b*(1.0-b),vec2(.73,1.07));
      float pool = uWet.x*smoothstep(.72,.86,basin+.12*uWet.x)
                       *smoothstep(.95,.995,n0.z)*(1.0-smoothstep(7.0,18.0,dc));
      if (pool > .002) {
        vec3 viewDir = (uCam-vW)/max(dc,.001);
        float grazing = 1.0-clamp(dot(viewDir,n0),0.0,1.0);
        float f2 = grazing*grazing;
        float fresnel = .045+.955*f2*f2*grazing;
        if (uEnvK.w < .5)
          cubeColor = textureLod(uWetEnv,reflect(-viewDir,n0).xzy,1.0).rgb;
        gEnv = mix(gEnv,cubeColor*(fresnel*uWet.z),pool);
        c.rgb *= 1.0-pool*(.16+.76*fresnel);
      }
    }
  } else if (uWet.x > 0.0 && uDetK.w > 0.5 && n0.z > 0.93 && dc < HR_SPEC_FAR && uCam.z > vW.z) {
    float film = uWet.x * smoothstep(0.93, 0.995, n0.z) * (1.0 - smoothstep(HR_SPEC_NEAR, HR_SPEC_FAR, dc));
    vec2 pos = vW.xy;
    float basin = wetNoise(pos * 0.58) * 0.67 + wetNoise(mat2(1.9,1.4,-1.4,1.9) * pos) * 0.33;
    float pool = film * smoothstep(0.59, 0.70, basin + 0.27 * uWet.x);
    waterMask = pool;
    c.rgb *= 1.0 - 0.13 * film - 0.23 * pool;
    if (pool > 0.001) {
      vec2 slope = 0.04 * n.xy;
      if (uWet.y > 0.0 && dc < 13.0)
        slope += wetRipple(pos * 1.85) * (uWet.y * (1.0 - smoothstep(7.0, 13.0, dc)));
      vec3 waterN = normalize(vec3(slope, 1.0));
      n = normalize(mix(n, waterN, pool * 0.92));
      gView = (uCam - vW) / max(0.001, dc);
      gSpecP = mix(gSpecP, 98.0, pool);
      gSpecK = mix(gSpecK, 0.48 * uWet.z, pool);
      if (uWet.z > 0.0 && (uEnvK.w > 0.5 || uWet.w > 0.5)) {
        float grazing = 1.0 - clamp(dot(waterN,gView), 0.0, 1.0);
        float f2 = grazing * grazing;
        float fresnel = 0.045 + 0.955 * f2*f2*grazing;
        vec3 dir = reflect(-gView, waterN).xzy;
        float lod = 1.65 - 1.4 * pool;
        vec3 sky = uEnvK.w > 0.5 ? textureLod(uEnv, dir, lod).rgb : textureLod(uWetEnv, dir, lod).rgb;
        gEnv = mix(gEnv, sky * (fresnel * uWet.z), pool);
        c.rgb *= 1.0 - pool * fresnel;
      }
    }
  }
  vec3 lit = hrLight(c.rgb, n, vW);
  float fog = 1.0 - exp(-uFogD * dc);
  lit = mix(lit, uFog, clamp(fog, 0.0, uFogM));
  if (uEnvK.w > 1.5) lit = gEnv; else if (uEnvK.w < -0.5) lit *= 0.15;   // отладка HR_NOENV=2: только отражение, прочее притушено
  // The scene FBO stores inverse puddle coverage in opaque alpha for the SSR pass.
  o = vec4(lit, uBlendA > 0.0 ? c.a*uBlendA : 1.0-waterMask);
})";
}

#ifdef HR_PC
bool pcGLSL330();
// Все встроенные шейдеры движка проходят через compileProgram. Сохраняем
// номера строк и оставшуюся часть строки после "precision ...;" у UI и FX.
static std::string desktopShader(const char* source) {
    std::string s(source);
    if (s.compare(0, 15, "#version 300 es") == 0) s.replace(0, 15, "#version 330 core");
    const char* remove[] = {"precision mediump float;", "precision highp float;", "precision highp int;",
                            "highp ", "mediump ", "lowp "};
    for (auto token : remove) {
        size_t len = strlen(token), i = 0;
        while ((i = s.find(token, i)) != std::string::npos) s.erase(i, len);
    }
    return s;
}
#endif

GLuint compileProgram(const char* vs, const char* fs) {
    auto sh = [](GLenum t, const char* s) {
#ifdef HR_PC
        std::string converted;
        if (pcGLSL330()) { converted = desktopShader(s); s = converted.c_str(); }
#endif
        GLuint h = glCreateShader(t);
        glShaderSource(h, 1, &s, nullptr); glCompileShader(h);
        GLint ok; glGetShaderiv(h, GL_COMPILE_STATUS, &ok);
        if (!ok) { char log[1024]{}; glGetShaderInfoLog(h, 1024, nullptr, log); LOGE("shader: %s %.18s %s", t == GL_VERTEX_SHADER ? "VS" : "FS", s, log); }
        return h;
    };
    GLuint p = glCreateProgram();
    GLuint v = sh(GL_VERTEX_SHADER, vs), f = sh(GL_FRAGMENT_SHADER, fs);
    glAttachShader(p, v); glAttachShader(p, f);
    glLinkProgram(p);
    glDeleteShader(v); glDeleteShader(f);
    GLint ok; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char log[1024]; glGetProgramInfoLog(p, 1024, nullptr, log); LOGE("link: %s", log); }
    return p;
}

static std::map<std::string, std::string> parseMat(const std::vector<uint8_t>& d) {
    std::map<std::string, std::string> r;
    std::string s(d.begin(), d.end()), line;
    size_t i = 0;
    while (i <= s.size()) {
        size_t e = s.find('\n', i);
        if (e == std::string::npos) e = s.size();
        line = s.substr(i, e - i); i = e + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string t) {
            size_t a = t.find_first_not_of(" \t\r\""), b = t.find_last_not_of(" \t\r\"");
            return a == std::string::npos ? std::string() : t.substr(a, b - a + 1);
        };
        r[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    return r;
}

static int fallbackSurface(const std::string& context, bool glass, bool decal) {
    if (decal) return 7;
    if (glass || context.find("glass") != std::string::npos) return 6;
    auto has = [&](const char* name) { return context.find(name) != std::string::npos; };
    if (has("wood") || has("plank")) return 1;
    if (has("fabric") || has("carpet") || has("curtain") || has("sofa")) return 2;
    if (has("metal") || has("steel") || has("locker") || has("cabinet")) return 3;
    if (has("plastic") || has("monitor") || has("cable")) return 4;
    if (has("tile") || has("ceramic") || has("porcelain")) return 5;
    return 0;
}

static GLuint makeSurfaceTexture(int kind) {
    constexpr int size = 64;
    static const int palettes[][3] = {
        {113, 109, 101}, {111, 77, 52}, {81, 89, 88}, {112, 121, 127},
        {77, 85, 91}, {148, 143, 131}, {94, 139, 147}, {0, 0, 0}
    };
    uint8_t rgba[size * size * 4];
    auto hash = [](unsigned n) {
        n ^= n >> 16;
        n *= 0x7feb352du;
        return (int)((n ^ (n >> 15)) & 31u);
    };
    for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
        const int i = y * size + x;
        int detail = hash(i) / 2 - 7;
        if (kind == 1) detail += hash(y * 19u + (x >> 4)) / 2 - 7;
        if (kind == 2) detail += ((x ^ y) & 1) ? 5 : -5;
        if (kind == 3) detail += hash(y * 131u) / 2 - 7;
        if (kind == 5 && (x % 32 < 2 || y % 32 < 2)) detail -= 33;
        for (int c = 0; c < 3; ++c) rgba[i * 4 + c] = (uint8_t)std::max(0, std::min(255, palettes[kind][c] + detail));
        rgba[i * 4 + 3] = kind == 7 ? 0 : kind == 6 ? 110 : 255;
    }
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size, size, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    return texture;
}

bool decodeTga(const std::vector<uint8_t>&, std::vector<uint8_t>&, int&, int&);

int Level::material(const Archives& A, const std::string& dir, const std::string& name,
                    const std::string& hint, const std::string& emissiveHint) {
    std::string lname = lower(name);
    std::string mp = dir + "materials/" + lname + ".mat";
    if (!A.has(mp)) mp = A.findByBase(lname, ".mat");
    std::string key = (mp.empty() ? "?" + lname : mp + "|" + lname) + "|" + lower(hint) + "|" + lower(emissiveHint);
    auto it = matIdx.find(key);
    if (it != matIdx.end()) return it->second;

    Material mt; mt.name = name;
    std::map<std::string, std::string> props;
    std::vector<uint8_t> md;
    if (!mp.empty() && A.read(mp, md)) props = parseMat(md);
    // текстура цвета: явно указанная, по имени материала (в Redux у имён вырезано первое "_d"),
    // по свечению (_e -> _d); у слоёных материалов дорог (USE_LAYER) — похожая замена
    std::vector<std::string> cand;
    if (!hint.empty()) cand.push_back(hint);
    if (props.count("Diffuse")) cand.push_back(props["Diffuse"]);
    cand.push_back(name); cand.push_back(name + "_d");
    if (props.count("Emissive")) { std::string e = props["Emissive"]; if (e.size() > 2 && e.substr(e.size() - 2) == "_e") cand.push_back(e.substr(0, e.size() - 2) + "_d"); }
    std::string cp = props["CustomParams"], sh = lower(props["Name"]);
    if (cp.find("USE_LAYER") != std::string::npos)
        cand.push_back(lname.find("road") != std::string::npos ? "asfalt_d" : lname.find("pav") != std::string::npos ? "pavement_d" : "has_ground_01_d");
    for (auto& c : cand) if (!A.findTexture(c).empty()) { mt.diffuse = c; break; }
    // Keep an explicit TGA reference when the archive has no corresponding DDS.
    if (mt.diffuse.empty() && !hint.empty() && !A.findByBase(hint, ".tga").empty()) mt.diffuse = hint;
    // Some meshes only bind a lamp map in metabin. Don't invent a diffuse texture for them.
    if (mt.diffuse.empty() && hint.empty() && !props.count("Diffuse") && !props.count("Emissive") &&
        !emissiveHint.empty() && !A.findTexture(emissiveHint).empty()) {
        props["Emissive"] = emissiveHint;
        mt.diffuse = "#000000ff";
        LOGI("material emission: %s (%s)", name.c_str(), emissiveHint.c_str());
    }
    // вода: Name = "water"; или пустой .mat с «водным» именем (szlam в dlc1_factory_inside) — без текстуры была белой
    bool water = sh == "water" || (mt.diffuse.empty() && sh.empty() && (lname.find("szlam") != std::string::npos || lname.find("water") != std::string::npos));
    if (mt.diffuse.empty() && water) {
        float c[4] = {0.41f, 0.28f, 0.14f, 1};
        std::string t = props["fWaterFogColor"]; for (auto& ch : t) if (ch == '(' || ch == ')' || ch == ',') ch = ' ';
        sscanf(t.c_str(), "%f %f %f %f", &c[0], &c[1], &c[2], &c[3]);
        char b[32]; snprintf(b, sizeof b, "#%02x%02x%02x%02x", (int)(std::min(1.f, c[0]) * 255), (int)(std::min(1.f, c[1]) * 255), (int)(std::min(1.f, c[2]) * 255), 200);
        mt.diffuse = b;
    }
    if (mt.diffuse.empty()) mt.diffuse = name + "_d";
    {   // карты нормалей и бликов: из блока материала, иначе по имени цвета (_d -> _n / _s)
        auto hn = nHints.find(lname), hs = sHints.find(lname);
        if (hn != nHints.end()) mt.normal = hn->second;
        if (hs != sHints.end()) mt.spec = hs->second;
        std::string dl = lower(mt.diffuse);
        if (dl.size() > 2 && dl.substr(dl.size() - 2) == "_d") {
            std::string b = dl.substr(0, dl.size() - 2);
            if (mt.normal.empty() && !A.findTexture(b + "_n").empty()) mt.normal = b + "_n";
            if (mt.spec.empty() && !A.findTexture(b + "_s").empty()) mt.spec = b + "_s";
        }
        if (!mt.normal.empty() && A.findTexture(lower(mt.normal)).empty()) mt.normal.clear();
        if (!mt.spec.empty() && A.findTexture(lower(mt.spec)).empty()) mt.spec.clear();
    }
    if (cp.find("USE_ALPHA_TEST") != std::string::npos) {
        // fAlphaTest = 0 задан явно — не режем (в альфе таких текстур маска блеска, а не прозрачность);
        // не задан — порог по умолчанию 0.5
        mt.alphaRef = props.count("fAlphaTest") ? std::max(0.f, (float)atof(props["fAlphaTest"].c_str())) : 0.5f;
    }
    mt.shader = sh;
    {   // параметры шейдера: число "2" или вектор "(a,b,c,d)"
        auto vec = [&](const char* k, float* v, int n) {
            auto it = props.find(k); if (it == props.end()) return false;
            std::string t = it->second; for (auto& ch : t) if (ch == '(' || ch == ')' || ch == ',') ch = ' ';
            float r[4]; int got = sscanf(t.c_str(), "%f %f %f %f", &r[0], &r[1], &r[2], &r[3]);
            if (got <= 0) return false;
            for (int i = 0; i < n; i++) v[i] = r[got == 1 ? 0 : std::min(i, got - 1)];
            return true;
        };
        if (props.count("Emissive")) mt.emissive = props["Emissive"];
        mt.cableStrip = lname == "kabel_em";
        if (mt.cableStrip && mt.emissive.empty()) {
            // Both maps are supplied in the .metabin. Its .mat only specifies
            // alpha test and scrolling, so the emissive slot would stay empty.
            mt.emissive = emissiveHint.empty() ? "kabel_alpha_em_e" : emissiveHint;
            if (hint.empty() && !props.count("Diffuse")) mt.diffuse = "kabel_alpha_em_d";
        }
        vec("fEmissiveMultiplier", mt.emisMul, 3);
        if (cp.find("USE_FRESNEL") != std::string::npos) {
            float c[4] = {0, 0, 0, 0}, pw[4] = {1, 1, 1, 1};
            vec("fFresnelColor", c, 4); vec("fFresnelPower", pw, 4);
            mt.fres[0] = c[0]; mt.fres[1] = c[1]; mt.fres[2] = c[2]; mt.fres[3] = std::max(0.05f, pw[0]);
        }
        if (cp.find("USE_BASE_UV_SCROLL") != std::string::npos) vec("BaseUVScaleScroll", mt.baseUV, 4);
        if (cp.find("USE_EMISSIVE_UV_SCROLL") != std::string::npos) mt.emisUVOn = vec("EmissiveUVScaleScroll", mt.emisUV, 4);
        vec("fSpecularMultiplier", &mt.specMul, 1);
        if (props.count("Detail") && !props["Detail"].empty()) mt.detail = props["Detail"];
        if (props.count("DetailNormal") && !props["DetailNormal"].empty()) mt.detailN = props["DetailNormal"];
        if (!mt.detail.empty() && A.findTexture(lower(mt.detail)).empty()) mt.detail.clear();
        if (!mt.detailN.empty() && A.findTexture(lower(mt.detailN)).empty()) mt.detailN.clear();
        if (!mt.detail.empty() || !mt.detailN.empty()) {
            vec("DetailNormalUVScaleScroll", mt.detUV, 4);
            if (cp.find("USE_DETAIL_NORMAL_UV_SCROLL") == std::string::npos) mt.detUV[2] = mt.detUV[3] = 0;
            if (cp.find("USE_DETAIL_NORMAL_SCALE") != std::string::npos) vec("fDetailNormalScale", &mt.detNScale, 1);
        }
        if (cp.find("USE_ENVMAP") != std::string::npos && props.count("EnvMap") && !props["EnvMap"].empty()) {
            mt.envmap = props["EnvMap"];
            float k[4] = {1, 1, 1, 0};
            auto it = props.find("fEnvMapMultiplier");
            if (it != props.end() && it->second.find('(') == std::string::npos) k[0] = (float)atof(it->second.c_str());   // число — только сила
            else vec("fEnvMapMultiplier", k, 4);
            mt.envK[0] = k[0]; mt.envK[1] = std::min(1.f, std::max(0.f, k[1])); mt.envK[2] = std::max(0.05f, k[2]);
            mt.envColored = cp.find("USE_ENVMAP_COLORED") != std::string::npos;
        }
        mt.unlit = (props.count("Lighting") && props["Lighting"] == "0") || cp.find("NO_LIGHTING") != std::string::npos;
    }
    mt.blend = sh == "translucent" || cp.find("USE_REFRACTION") != std::string::npos;
    mt.decal = props.count("DecalEnable") && props["DecalEnable"] != "0";
    {   // наклейки (DecalMode != 0 в .mat, либо текстура из textures/decals без своего .mat): форма пятна —
        // только в альфе, цвет вокруг белый/чёрный; непрозрачными они ложились на пол белыми квадратами
        bool dm = props.count("DecalMode") && atoi(props["DecalMode"].c_str()) != 0;
        // текстура из textures/decals: наклейка, даже если у .mat есть другие ключи (decals_03 — плакаты, decals_05 — надписи:
        // фон в альфе чёрный, непрозрачными они давали чёрные щиты и пятна); явный DecalMode = 0 — не наклейка
        bool dm0 = props.count("DecalMode") && atoi(props["DecalMode"].c_str()) == 0 && props["DecalMode"].find_first_of("0123456789") != std::string::npos;
        bool dtex = !dm0 && sh != "translucent" && lower(A.findTexture(mt.diffuse)).find("/decals/") != std::string::npos;
        if (dm || dtex) {
            mt.decal = true;
            if (mt.alphaRef <= 0.f || mt.alphaRef >= 0.99f) { mt.blend = true; mt.alphaRef = 0.f; }   // смешивание, а не отсечение
        }
    }
    // У дождя есть служебные блокеры и прозрачные слои. Поиск подстроки "rain"
    // также удалял лифт train_lift, весь tk_train и пол plac_boss2_no_rain.
    const bool rainBlock = lname.rfind("rainblock", 0) == 0 || lname.rfind("rain_block", 0) == 0 ||
                           lname == "camera_rain_plane" || sh == "rainbox";
    const bool rainLayer = lname == "trickle_rain" || lname == "rain" || lname == "rain_capsule" || lname == "rain_body";
    mt.skip = rainBlock || (rainLayer && !mt.blend) || lname.find("collision") != std::string::npos || lname.find("colision") != std::string::npos ||
              lname.rfind("shadowcaster", 0) == 0 || lname.rfind("walkmesh", 0) == 0 || lname.find("occluder") != std::string::npos ||
              lname.find("invisible") != std::string::npos || sh == "invisible" ||
              lname.rfind("invis", 0) == 0 || lname.empty() || lname.find("blocker") != std::string::npos ||
              lname.find("trigger") != std::string::npos || lname.rfind("nav_", 0) == 0;
    if (water) mt.blend = true;
    // Restrict procedural puddles to outdoor materials. Authored water keeps its own shader.
    mt.rainSurface = lname.find("no_rain")==std::string::npos && (
        lname.find("ground_hasel")!=std::string::npos || lname.find("_road_")!=std::string::npos ||
        lname.find("_pav_")!=std::string::npos || lname.rfind("plac_",0)==0 ||
        lname.rfind("rainplac_",0)==0 || lname.find("kaluza")!=std::string::npos);
    {
        int grp = props.count("PhysicsCollisionGroup") ? atoi(props["PhysicsCollisionGroup"].c_str()) : -1;
        mt.noCol = mt.skip || rainLayer || grp == 0 || grp == 3 || grp == 5 || grp == 6 || water || lname.find("floating_crap") != std::string::npos;
        if (props.count("NoDraw") && atoi(props["NoDraw"].c_str()) != 0) mt.skip = true;   // не рисуется; столкновения — по группе
        // shadowcaster / occluder: NoDraw-заготовки только для теней и отсечения — в .mopp они есть, но сталкиваться не должны
        // (крупнее видимой геометрии — невидимые стены на путях: аудит, 12 случаев)
        mt.moppOff = grp == 0 || grp == 3 || grp == 5 || grp == 6 || water || rainBlock || rainLayer ||
                     lname.rfind("shadowcaster", 0) == 0 || lname.find("occluder") != std::string::npos ||
                     lname.rfind("walkmesh", 0) == 0 || lname.rfind("nav_", 0) == 0 || lname.find("trigger") != std::string::npos ||
                     lname.find("floating_crap") != std::string::npos;
    }
    if (mt.skip && getenv("HR_AUDIT")) LOGI("audit: служебный материал '%s' shader '%s' tex '%s' (%s)", name.c_str(), sh.c_str(), mt.diffuse.c_str(), mp.c_str());
    if (!mt.skip && lname.find("rain") != std::string::npos && getenv("HR_AUDIT"))
        LOGI("audit: visible '%s' tex '%s' mopp %d (%s)", name.c_str(), mt.diffuse.c_str(), !mt.moppOff, dir.c_str());
    mt.surfaceFallback = fallbackSurface(lname + " " + dir, mt.blend, mt.decal);
    if (!mt.skip && mt.diffuse[0] != '#' && A.findTexture(mt.diffuse).empty() && A.findByBase(mt.diffuse, ".tga").empty())
        LOGI("material fallback: %s (%s) @ %s", name.c_str(), mt.diffuse.c_str(), dir.c_str());
    mt.tex = white;
    int id = (int)mats.size();
    mats.push_back(mt);
    matIdx[key] = id;
    if (!mt.skip) texQueue.push_back(id);
    return id;
}

int Level::loadModel(const Archives& A, const std::string& rhmPath) {
    auto it = modelIdx.find(rhmPath);
    if (it != modelIdx.end()) return it->second;
    modelIdx[rhmPath] = -1;
    std::string base = rhmPath.substr(0, rhmPath.size() - 4);
    std::vector<uint8_t> d, m;
    if (!A.read(rhmPath, d) || d.size() < 16 || memcmp(d.data(), "RHM ", 4) != 0) { error = "нет " + rhmPath; return -1; }
    if (!A.read(base + ".metabin", m) || m.size() < 0x28) { error = "нет " + base + ".metabin"; return -1; }
    uint32_t ic, vc, n;
    memcpy(&ic, &m[0x1C], 4); memcpy(&vc, &m[0x20], 4); memcpy(&n, &m[0x24], 4);
    if (vc == 0 || 0x10 + 32ull * vc + 2ull * ic != d.size()) { error = "размер .rhm не совпадает: " + rhmPath; return -1; }

    Model md; md.verts = vc; md.path = rhmPath;
    std::string dir = rhmPath.substr(0, rhmPath.find_last_of('/') + 1);
    // после подсеток в .metabin лежат текстуры материалов: имя, "Diffuse", файл, ...
    std::vector<std::string> subNames; std::map<std::string, std::string> hints, emissionHints;
    std::set<uint32_t> shardSub;   // осколки разрушаемого объекта (узлы s_*)
    std::map<uint32_t,int> wagonNodes;
    const bool wagon = rhmPath.find("/junkyard_wagon/")!=std::string::npos;
    const bool displayProp = dir.find("/bench_") != std::string::npos || dir.find("/zappelin_") != std::string::npos ||
                             dir.find("/sign_") != std::string::npos || dir.find("/kiosk_") != std::string::npos ||
                             dir.find("/hologram_") != std::string::npos || dir.find("/kasa_") != std::string::npos;
    {
        size_t q = 0x28;
        for (uint32_t i = 0; i < n && q + 4 <= m.size(); i++) {
            uint32_t l; memcpy(&l, &m[q], 4); q += 4;
            if (q + l + 44 > m.size()) break;
            subNames.emplace_back((const char*)&m[q], l); q += l + 44;
        }
        std::vector<std::string> tok;
        std::vector<size_t> nodeOffsets;
        while (q + 4 <= m.size()) {
            uint32_t l; memcpy(&l, &m[q], 4);
            bool ok = l > 0 && l < 256 && q + 4 + l <= m.size();
            for (uint32_t j = 0; ok && j < l; j++) ok = m[q + 4 + j] >= 32 && m[q + 4 + j] < 127;
            if (ok) {
                tok.emplace_back((const char*)&m[q + 4], l);
                q += 4 + l;
                if (wagon || displayProp) nodeOffsets.push_back(q);
            } else q++;
        }
        // блок материала: пары ключ/значение ("Diffuse", файл, ...), в конце "Material", имя
        std::string diff, nrm, spc, emission;
        size_t afterMat = 0;
        for (size_t i = 0; i + 1 < tok.size(); i++) {
            if (tok[i] == "Diffuse") diff = tok[i + 1];
            else if (tok[i] == "Normal") nrm = tok[i + 1];
            else if (tok[i] == "Specular") spc = tok[i + 1];
            else if (tok[i] == "Emissive") emission = tok[i + 1];
            else if (tok[i] == "Material") {
                const std::string& mn = tok[i + 1];
                if (!diff.empty() && !hints.count(mn)) hints[mn] = diff;
                if (!emission.empty() && (diff.empty() || lower(mn)=="kabel_em")) emissionHints.emplace(mn, emission);
                if (!nrm.empty() && !nHints.count(lower(mn))) nHints[lower(mn)] = nrm;
                if (!spc.empty() && !sHints.count(lower(mn))) sHints[lower(mn)] = spc;
                diff.clear(); nrm.clear(); spc.clear(); emission.clear(); i++;
                afterMat = i + 1;
            }
        }
        // после блоков материалов — имена узлов подсеток по порядку. У разрушаемых (бочки, батареи, ящики)
        // целый объект — "d_<имя>", а осколки "s_*" показываются только после разрушения: без этого они
        // ложились поверх целого объекта чужой текстурой (burned_rust)
        if (wagon && afterMat>0) {
            // Each node owns a *range* of material sections. With 48 nodes
            // and 52 sections, one name per section would include all debris.
            const char* names[] = {"d_wagon_root","d_magnet_root","d_magnet_rope_01","d_magnet_rope_02"};
            for (size_t j=afterMat; j<tok.size(); ++j) {
                const size_t off=nodeOffsets[j]+24;
                if (off+8>m.size()) continue;
                uint32_t first,count;
                memcpy(&first,m.data()+off,4); memcpy(&count,m.data()+off+4,4);
                if (first>=n || count>n-first) continue;
                for (uint32_t k=first;k<first+count;++k) {
                    if (tok[j].rfind("s_",0)==0) shardSub.insert(k);
                    for (int b=0;b<4;++b) if (tok[j]==names[b]) wagonNodes[k]=b;
                }
            }
        } else if (displayProp && afterMat>0 && afterMat+1<tok.size() && tok.size()-afterMat<n &&
                   tok[afterMat].rfind("d_00_",0)==0) {
            // A sign can have several materials per node. The two bent sections
            // of bench_neon_01_a, for example, own four submeshes in total and
            // would otherwise cut through the active display. Accept a split
            // only if all ranges form a complete intact + debris partition.
            uint32_t end=0, intact=0;
            for (size_t j=afterMat; j<tok.size(); ++j) {
                const size_t off=nodeOffsets[j]+24;
                if (off+8>m.size() || (j!=afterMat && tok[j].rfind("s_01_",0)!=0)) { intact=0; break; }
                uint32_t first,count;
                memcpy(&first,m.data()+off,4); memcpy(&count,m.data()+off+4,4);
                if (first!=end || !count || count>n-end) { intact=0; break; }
                end+=count;
                if (j==afterMat) intact=end;
            }
            if (end==n && intact>0 && intact<n) {
                for (uint32_t k=intact;k<n;++k) shardSub.insert(k);
                if (getenv("HR_AUDIT")) LOGI("display mesh: %s intact=%u debris=%u",rhmPath.c_str(),intact,n-intact);
            }
        } else if (afterMat > 0 && tok.size() - afterMat == n) {
            bool hasD = false;
            for (size_t i = afterMat; i < tok.size(); i++) if (tok[i].rfind("d_", 0) == 0) hasD = true;
            if (hasD) for (uint32_t i = 0; i < n; i++) if (tok[afterMat + i].rfind("s_", 0) == 0) shardSub.insert(i);
        }
    }
    size_t o = 0x28;
    std::map<uint32_t, int> subMat;   // номер подсетки в .rhm -> материал (для .mopp)
    for (int k = 0; k < 3; k++) { md.bmin[k] = 1e30f; md.bmax[k] = -1e30f; }
    for (uint32_t i = 0; i < n && o + 4 <= m.size(); i++) {
        uint32_t l; memcpy(&l, &m[o], 4); o += 4;
        if (o + l + 44 > m.size()) break;
        std::string name((const char*)&m[o], l); o += l;
        SubMesh s{};
        memcpy(s.bmin, &m[o], 12); memcpy(s.bmax, &m[o + 12], 12); o += 24;
        memcpy(&s.vStart, &m[o], 4); memcpy(&s.iStart, &m[o + 4], 4); memcpy(&s.triCount, &m[o + 8], 4); o += 20;
        if (s.iStart + 3ull * s.triCount > ic) continue;
        if (shardSub.count(i)) continue;
        if (wagonNodes.count(i)) s.rigidNode=(int8_t)wagonNodes[i];
        s.mat = material(A, dir, name, hints.count(name) ? hints[name] : std::string(),
                         emissionHints.count(name) ? emissionHints[name] : std::string());
        subMat[i] = s.mat;
        for (int k = 0; k < 3; k++) { md.bmin[k] = std::min(md.bmin[k], s.bmin[k]); md.bmax[k] = std::max(md.bmax[k], s.bmax[k]); }
        md.tris += s.triCount;
        md.subs.push_back(s);
    }
    if (md.subs.empty()) { error = "пустая модель " + rhmPath; return -1; }
    std::stable_sort(md.subs.begin(), md.subs.end(), [&](const SubMesh& a, const SubMesh& b) {
        if (mats[a.mat].blend != mats[b.mat].blend) return !mats[a.mat].blend;
        return a.mat < b.mat;
    });
    // треугольники для столкновений: всё непрозрачное, кроме декалей и служебного
    const uint16_t* ind = (const uint16_t*)&d[0x10 + 32ull * vc];
#ifdef HR_PC
    if (const char* pr = getenv("HR_PROBE")) {   // отладка: треугольники модели над/под точкой XY (локально)
        float px = 0, py = 0; sscanf(pr, "%f,%f", &px, &py);
        for (auto& s : md.subs) for (uint32_t t = 0; t < s.triCount; t++) {
            float P[3][3];
            for (int k = 0; k < 3; k++) { uint32_t vi = s.vStart + ind[s.iStart + 3 * t + k]; memcpy(P[k], &d[0x10 + 32ull * std::min(vi, vc - 1)], 12); }
            float d0 = (P[1][0] - P[0][0]) * (py - P[0][1]) - (P[1][1] - P[0][1]) * (px - P[0][0]);
            float d1 = (P[2][0] - P[1][0]) * (py - P[1][1]) - (P[2][1] - P[1][1]) * (px - P[1][0]);
            float d2 = (P[0][0] - P[2][0]) * (py - P[2][1]) - (P[0][1] - P[2][1]) * (px - P[2][0]);
            if ((d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0)) {
                const Material& mt = mats[s.mat];
                LOGI("probe %s: z %.2f mat '%s' tex '%s' skip %d blend %d decal %d", rhmPath.c_str(), (P[0][2] + P[1][2] + P[2][2]) / 3, mt.name.c_str(), mt.diffuse.c_str(), mt.skip, mt.blend, mt.decal);
            }
        }
    }
#endif
    for (auto& s : md.subs) {
        const Material& mt = mats[s.mat];
        if (mt.noCol || mt.blend || mt.decal) continue;
#ifdef HR_PC
        if (getenv("HR_COLMATS")) LOGI("colmat %s | %s | %s | %s | a%.2f | %u", rhmPath.c_str(), mt.name.c_str(), mt.shader.c_str(), mt.diffuse.c_str(), mt.alphaRef, s.triCount);
#endif
        md.colMat.insert(md.colMat.end(), s.triCount, (int)s.mat);
        for (uint32_t t = 0; t < s.triCount; t++)
            for (int k = 0; k < 3; k++) {
                uint32_t vi = s.vStart + ind[s.iStart + 3 * t + k];
                const float* p = (const float*)&d[0x10 + 32ull * std::min(vi, vc - 1)];
                md.colTris.insert(md.colTris.end(), p, p + 3);
            }
    }
    // столкновения оригинала: <модель>.mopp (Havok). Заголовок: версия, размер, N; N записей (смещение и длина MOPP-кода,
    // начало индексов, число треугольников, номер подсетки .rhm); u32 NV + NV*float3; u32 NI + NI*u16 — индексы каждой
    // записи от своей базы вершин (база = сумма max+1 предыдущих). Ступеньки там пандусы, без мелочей и перил.
    {
        static int noMopp = -1;
        if (noMopp < 0) { const char* v = getenv("HR_NOMOPP"); noMopp = v && *v == '1'; }
        std::string mp = rhmPath.substr(0, rhmPath.size() - 4) + ".mopp";
        std::vector<uint8_t> q;
        if (!noMopp && A.has(mp) && A.read(mp, q) && q.size() > 16) {
            auto u32 = [&](size_t at) { uint32_t v = 0; if (at + 4 <= q.size()) memcpy(&v, &q[at], 4); return v; };
            uint32_t ne = u32(8);
            size_t vo = 12 + 20ull * ne;
            uint32_t nv = u32(vo);
            size_t io = vo + 4 + 12ull * nv;
            uint32_t ni = u32(io);
            bool ok = ne > 0 && ne < 1000000 && io + 4 + 2ull * ni <= q.size();
            std::vector<float> ct; std::vector<int> cm;
            uint32_t base = 0, bad = 0, skipped = 0;
            for (uint32_t e = 0; ok && e < ne; e++) {
                uint32_t i0 = u32(12 + 20 * e + 8), tc = u32(12 + 20 * e + 12), sid = u32(12 + 20 * e + 16);
                if (i0 + 3ull * tc > ni) { ok = false; break; }
                const uint8_t* ix = &q[io + 4 + 2ull * i0];
                uint32_t mx = 0;
                for (uint32_t k = 0; k < 3 * tc; k++) { uint16_t v; memcpy(&v, ix + 2 * k, 2); mx = std::max<uint32_t>(mx, v); }
                auto sm = subMat.find(sid);
                bool use = !shardSub.count(sid);
                if (sm == subMat.end()) bad++;
                else if (mats[sm->second].moppOff) use = false;   // группы 0/3/5/6 (без столкновений, только NPC, дождь), дождь/навигация
                if (!use) skipped += tc;
                for (uint32_t t = 0; use && t < tc; t++) {
                    for (int k = 0; k < 3; k++) {
                        uint16_t v; memcpy(&v, ix + 2 * (3 * t + k), 2);
                        uint32_t vi = base + v;
                        if (vi >= nv) { ok = false; break; }
                        float p[3]; memcpy(p, &q[vo + 4 + 12ull * vi], 12);
                        ct.insert(ct.end(), p, p + 3);
                    }
                    cm.push_back(sm != subMat.end() ? sm->second : -1);
                }
                if (tc) base += mx + 1;
            }
            if (ok && base == nv && !ct.empty()) {
                LOGI("mopp %s: %zu tris (рендер %zu), записей %u, без подсетки %u, пропущено %u", mp.c_str(), cm.size(), md.colMat.size(), ne, bad, skipped);
                md.colTris.swap(ct); md.colMat.swap(cm);
            } else LOGI("mopp %s: не разобран (ok %d, база %u из %u)", mp.c_str(), ok, base, nv);
        }
    }

    glGenVertexArrays(1, &md.vao); glBindVertexArray(md.vao);
    glGenBuffers(1, &md.vbo); glBindBuffer(GL_ARRAY_BUFFER, md.vbo);
    glBufferData(GL_ARRAY_BUFFER, 32ll * vc, &d[0x10], GL_STATIC_DRAW);
    glGenBuffers(1, &md.ibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, md.ibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, 2ll * ic, &d[0x10 + 32ull * vc], GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 32, (void*)16);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_INT_2_10_10_10_REV, GL_TRUE, 32, (void*)20);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_HALF_FLOAT, GL_FALSE, 32, (void*)24);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_INT_2_10_10_10_REV, GL_TRUE, 32, (void*)12);
    glBindVertexArray(0);

    md.raw = std::move(d);
    int id = (int)models.size();
    models.push_back(std::move(md));
    modelIdx[rhmPath] = id;
    return id;
}

static void xform(const float* m, const float* p, float* r) {
    for (int i = 0; i < 3; i++) r[i] = m[i] * p[0] + m[4 + i] * p[1] + m[8 + i] * p[2] + m[12 + i];
}

static float diffuseFilterLimit(int request) {
    if (request<=1) return 1.f;
#ifdef HR_PC
    if (!glGetFloatv || !glGetStringi || !glTexParameterf) return 1.f;
#endif
    GLint major=0,minor=0,n=0;
    glGetIntegerv(GL_MAJOR_VERSION,&major);
    glGetIntegerv(GL_MINOR_VERSION,&minor);
    const char* version=(const char*)glGetString(GL_VERSION);
    const bool desktop=version && !strstr(version,"OpenGL ES");
    bool supported=desktop && (major>4 || (major==4 && minor>=6));
    if (!supported) glGetIntegerv(GL_NUM_EXTENSIONS,&n);
    for (GLint i=0;i<n && !supported;++i) {
        const char* ext=(const char*)glGetStringi(GL_EXTENSIONS,i);
        supported=ext && (!strcmp(ext,"GL_EXT_texture_filter_anisotropic") ||
                          !strcmp(ext,"GL_ARB_texture_filter_anisotropic"));
    }
    if (!supported) return 1.f;
    GLfloat limit=1.f;
    glGetFloatv(0x84FF,&limit); // GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT
    return limit>1.f ? std::min(limit,(float)std::min(request,16)) : 1.f;
}

bool Level::begin(const Archives& A, const std::string& rhmPath) {
    diffuseAniso=diffuseFilterLimit(aniso);
    path = rhmPath;
    prog = compileProgram(VS, levelFS().c_str());
    uVP = glGetUniformLocation(prog, "uVP"); uModel = glGetUniformLocation(prog, "uModel");
    uCam = glGetUniformLocation(prog, "uCam"); uAlpha = glGetUniformLocation(prog, "uAlpha");
    uTex = glGetUniformLocation(prog, "uTex"); uBlendA = glGetUniformLocation(prog, "uBlendA");
    uNrm = glGetUniformLocation(prog, "uNrm"); uHasN = glGetUniformLocation(prog, "uHasN");
    uEm = glGetUniformLocation(prog, "uEm"); uEmT = glGetUniformLocation(prog, "uEmT"); uFres = glGetUniformLocation(prog, "uFres");
    uBaseUV = glGetUniformLocation(prog, "uBaseUV"); uEmUV = glGetUniformLocation(prog, "uEmUV"); uMatK = glGetUniformLocation(prog, "uMatK"); uTime = glGetUniformLocation(prog, "uTime");
    uEnv = glGetUniformLocation(prog, "uEnv"); uEnvK = glGetUniformLocation(prog, "uEnvK");
    uWet = glGetUniformLocation(prog, "uWet"); uWetEnv = glGetUniformLocation(prog, "uWetEnv");
    uLowWet = glGetUniformLocation(prog, "uLowWet");
    uDet = glGetUniformLocation(prog, "uDet"); uDetN = glGetUniformLocation(prog, "uDetN");
    uDetK = glGetUniformLocation(prog, "uDetK"); uDetUV = glGetUniformLocation(prog, "uDetUV");
    uFog = glGetUniformLocation(prog, "uFog"); uFogD = glGetUniformLocation(prog, "uFogD"); uFogM = glGetUniformLocation(prog, "uFogM");
    lu.init(prog);
    uint32_t wpx = 0xFFB0B0B0;
    glGenTextures(1, &white); glBindTexture(GL_TEXTURE_2D, white);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, &wpx);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

    int id = loadModel(A, rhmPath);
    if (id < 0) return false;
    const Model& md = models[id];
    vertCount = md.verts; triTotal = md.tris;
    memcpy(bmin, md.bmin, 12); memcpy(bmax, md.bmax, 12);

    // точка появления по умолчанию: медиана вершин (обычно улица, а не край карты)
    std::vector<float> xs, ys, zs;
    const std::vector<float>& ct = md.colTris;
    for (size_t i = 0; i + 2 < ct.size(); i += 3 * 37) { xs.push_back(ct[i]); ys.push_back(ct[i + 1]); zs.push_back(ct[i + 2]); }
    if (!xs.empty()) {
        auto med = [](std::vector<float>& v) { std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; };
        spawn[0] = med(xs); spawn[1] = med(ys); spawn[2] = med(zs) + 2.0f;
    }
    float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    col.clear();
    addInstance(id, I, true);
    LOGI("level %s: %u verts, %zu tris, %zu subs, %zu materials", rhmPath.c_str(), md.verts, md.tris, md.subs.size(), mats.size());
    return true;
}

void Level::addInstance(int id, const float* m, bool collide) {
    Model& md = models[id];
    Instance in; in.model = id; memcpy(in.m, m, 64);
    float c[3] = {(md.bmin[0] + md.bmax[0]) / 2, (md.bmin[1] + md.bmax[1]) / 2, (md.bmin[2] + md.bmax[2]) / 2};
    float e[3] = {md.bmax[0] - c[0], md.bmax[1] - c[1], md.bmax[2] - c[2]};
    xform(m, c, in.c);
    float sc = sqrtf(std::max({m[0] * m[0] + m[1] * m[1] + m[2] * m[2], m[4] * m[4] + m[5] * m[5] + m[6] * m[6], m[8] * m[8] + m[9] * m[9] + m[10] * m[10]}));
    in.r = sqrtf(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]) * sc;
    inst.push_back(in);
    if (collide) {
        col.curOwner = (int)inst.size() - 1;
        const std::vector<float>& t = md.colTris;
        for (size_t i = 0; i + 8 < t.size(); i += 9) {
            float a[3], b[3], cc[3];
            xform(m, &t[i], a); xform(m, &t[i + 3], b); xform(m, &t[i + 6], cc);
            col.curTag = i / 9 < md.colMat.size() ? md.colMat[i / 9] : -1;
            col.addTriangle(a, b, cc);
        }
        col.curOwner = -1; col.curTag = -1;
    }
}

bool Level::addProp(const Archives& A, const std::string& meshPath, const float* m, bool collide) {
    const std::string path = A.resolveMesh(meshPath);
    if (path.empty()) { error = "нет модели " + meshPath; return false; }
    int id = loadModel(A, path);
    if (id < 0) return false;
    addInstance(id, m, collide);
    return true;
}

int Level::addPropInstance(const Archives& A, const std::string& meshPath, const float* m, bool collide, bool hidden) {
    const std::string path = A.resolveMesh(meshPath);
    if (path.empty()) { error = "нет модели " + meshPath; return -1; }
    int id = loadModel(A, path);
    if (id < 0) return -1;
    addInstance(id, m, collide);
    inst.back().hidden = hidden;
    inst.back().dyn = true;
    if (hidden) col.setGroupOn((int)inst.size() - 1, false);
    return (int)inst.size() - 1;
}

void Level::bindWagon(const Archives& A,int id,const std::string& base) {
    std::vector<uint8_t> data;
    std::vector<Skeleton> skeletons;
    if (!A.read(base+"_skeleton.hkt",data) || !loadHkt(data,&skeletons,nullptr) || skeletons.empty()) return;
    Wagon w;
    w.id=id;
    w.skeleton=std::move(skeletons[0]);
    const char* names[]={"wagon_root","magnet_root","magnet_rope_01","magnet_rope_02"};
    for (int b=0;b<4;b++) {
        auto& bones=w.skeleton.names;
        auto it=std::find(bones.begin(),bones.end(),names[b]);
        if (it==bones.end()) return;
        w.bones[b]=int(it-bones.begin());
    }
    const char* states[]={"up","down","idle"};
    for (int i=0;i<3;i++) {
        std::vector<Clip> clips;
        if (!A.read(base.substr(0,base.rfind('/')+1)+"animations/"+states[i]+".hkt",data) ||
            !loadHkt(data,nullptr,&clips) || clips.empty() || clips[0].duration<=0) return;
        w.clips[i]=std::move(clips[0]);
    }
    // The Idle entry starts with the hoist. Keep the end of the lift
    // suspended with the authored idle clip until the panel releases it.
    inst[id].wagon=int(wagons.size());
    wagons.push_back(std::move(w));
    stepWagons(0);
    LOGI("wagon: instance %d, %zu intact sections, lift %.2fs",id,models[inst[id].model].subs.size(),wagons.back().clips[0].duration);
}

void Level::playWagon(int id,const std::string& action) {
    if (id<0 || id>=int(inst.size()) || inst[id].wagon<0) return;
    auto& w=wagons[inst[id].wagon];
    if (action.find("Down")!=std::string::npos) w.clip=1;
    else if (action.find("Up")!=std::string::npos && w.clip==1) w.clip=0;
    else return;
    w.time=0;
}

void Level::stepWagons(float dt) {
    for (auto& w:wagons) {
        w.time+=dt;
        if (w.clip==0 && w.time>=w.clips[0].duration) {
            w.time-=w.clips[0].duration;
            w.clip=2;
        }
        const Clip& clip=w.clips[w.clip];
        if (w.clip==1 && w.time-dt>=clip.duration) continue;
        clip.sample(w.time,w.clip==2,w.skeleton,w.pose);
        skinPalette(w.skeleton,w.pose,w.bonesWorld,w.palette);
        for (int k=0;k<4;k++)
            mat4Mul(inst[w.id].m,w.palette.data()+16*w.bones[k],w.matrices[k]);
        if (shadowMode==3) shadowDirty=true;
    }
}

void Level::unmerge(int i) {
    if (i < 0 || i >= (int)inst.size()) return;
    Instance& in = inst[i];
    if (!in.merged || !in.mergeDyn) return;
    in.merged = false;
    if (!bibo || in.ranges.empty()) return;
    // В desktop core привязка индексного буфера при VAO 0 недопустима.
    // Обновление через COPY_WRITE не меняет индексный буфер текущего VAO.
    glBindBuffer(GL_COPY_WRITE_BUFFER, bibo);
    static std::vector<uint32_t> zeros;
    for (auto& r : in.ranges) {
        if (zeros.size() < r.second) zeros.assign(r.second, 0);
        glBufferSubData(GL_COPY_WRITE_BUFFER, r.first * 4ull, r.second * 4ull, zeros.data());   // вырожденные треугольники
    }
    glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
    in.ranges.clear();
}

void Level::moveInstance(int i, const float* m) {
    if (i < 0 || i >= (int)inst.size()) return;
    unmerge(i);
    Instance& in = inst[i];
    const Model& md = models[in.model];
    if (shadowMode == 3 && memcmp(in.m, m, 64)) shadowDirty = true;
    memcpy(in.m, m, 64);
    float c[3] = {(md.bmin[0] + md.bmax[0]) / 2, (md.bmin[1] + md.bmax[1]) / 2, (md.bmin[2] + md.bmax[2]) / 2};
    xform(m, c, in.c);
}

static uint32_t packN(const float* n) {
    uint32_t r = 0;
    for (int k = 0; k < 3; k++) {
        int v = (int)lroundf(std::min(1.f, std::max(0.f, n[k] * 0.5f + 0.5f)) * 1023.f);
        r |= (uint32_t)v << (10 * k);
    }
    return r;
}

void Level::buildBatches() { buildBatchesCPU(); uploadBatches(); }

void Level::buildBatchesCPU() {
    auto t0 = std::chrono::steady_clock::now();
    struct Acc { std::vector<uint8_t> v; std::vector<uint32_t> i; float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f}; };
    std::map<std::tuple<int, int, int, int, int>, Acc> acc;
    const float CELL = 16.f;
    std::vector<int> remap;
    struct Rec { size_t ii; const Acc* a; size_t s, n; };
    std::vector<Rec> recs;
    for (size_t ii = 0; ii < inst.size(); ii++) {
        Instance& in = inst[ii];
        if (in.dyn && (!in.mergeDyn || in.hidden)) continue;
        const Model& md = models[in.model];
        if (md.raw.empty()) continue;
        const float* m = in.m;
        float nm[9];
        for (int c = 0; c < 3; c++) {
            float l = sqrtf(m[c * 4] * m[c * 4] + m[c * 4 + 1] * m[c * 4 + 1] + m[c * 4 + 2] * m[c * 4 + 2]);
            for (int k = 0; k < 3; k++) nm[c * 3 + k] = l > 0 ? m[c * 4 + k] / l : 0;
        }
        const uint8_t* vb = &md.raw[0x10];
        const uint16_t* ib = (const uint16_t*)&md.raw[0x10 + 32ull * md.verts];
        int small = in.mergeDyn ? 2 : (ii > 0 && in.r < 2.f) ? 1 : 0;
        for (const SubMesh& sm : md.subs) {
            if (mats[sm.mat].skip) continue;
            float c[3];
            if (ii == 0) { float lc[3] = {(sm.bmin[0] + sm.bmax[0]) / 2, (sm.bmin[1] + sm.bmax[1]) / 2, (sm.bmin[2] + sm.bmax[2]) / 2}; xform(m, lc, c); }
            else memcpy(c, in.c, 12);
            auto key = std::make_tuple((int)floorf(c[0] / CELL), (int)floorf(c[1] / CELL), (int)floorf(c[2] / CELL), sm.mat, small);
            Acc& A = acc[key];
            size_t i0 = A.i.size();
            uint16_t lo = 0xFFFF, hi = 0;
            for (uint32_t t = 0; t < sm.triCount * 3; t++) { uint16_t x = ib[sm.iStart + t]; lo = std::min(lo, x); hi = std::max(hi, x); }
            if (lo > hi) continue;
            remap.assign(hi - lo + 1, -1);
            for (uint32_t t = 0; t < sm.triCount * 3; t++) {
                uint32_t li = ib[sm.iStart + t];
                int& r = remap[li - lo];
                if (r < 0) {
                    uint32_t vi = std::min<uint32_t>(sm.vStart + li, md.verts - 1);
                    const uint8_t* sv = vb + 32ull * vi;
                    r = (int)(A.v.size() / 32);
                    A.v.insert(A.v.end(), sv, sv + 32);
                    uint8_t* dv = &A.v[A.v.size() - 32];
                    float p[3], w[3]; memcpy(p, sv, 12); xform(m, p, w); memcpy(dv, w, 12);
                    for (int k = 0; k < 3; k++) { A.mn[k] = std::min(A.mn[k], w[k]); A.mx[k] = std::max(A.mx[k], w[k]); }
                    uint32_t pn; memcpy(&pn, sv + 20, 4);
                    float n[3] = {((pn & 1023) / 1023.f) * 2 - 1, (((pn >> 10) & 1023) / 1023.f) * 2 - 1, (((pn >> 20) & 1023) / 1023.f) * 2 - 1};
                    float wn[3] = {nm[0] * n[0] + nm[3] * n[1] + nm[6] * n[2], nm[1] * n[0] + nm[4] * n[1] + nm[7] * n[2], nm[2] * n[0] + nm[5] * n[1] + nm[8] * n[2]};
                    uint32_t q = packN(wn) | (pn & 0xC0000000u); memcpy(dv + 20, &q, 4);
                    uint32_t pt; memcpy(&pt, sv + 12, 4);
                    float tg[3] = {((pt & 1023) / 1023.f) * 2 - 1, (((pt >> 10) & 1023) / 1023.f) * 2 - 1, (((pt >> 20) & 1023) / 1023.f) * 2 - 1};
                    float wt[3] = {nm[0] * tg[0] + nm[3] * tg[1] + nm[6] * tg[2], nm[1] * tg[0] + nm[4] * tg[1] + nm[7] * tg[2], nm[2] * tg[0] + nm[5] * tg[1] + nm[8] * tg[2]};
                    uint32_t qt = packN(wt) | (pt & 0xC0000000u); memcpy(dv + 12, &qt, 4);
                }
                A.i.push_back((uint32_t)r);
            }
            if (in.mergeDyn) recs.push_back({ii, &A, i0, A.i.size() - i0});
        }
        in.merged = true;
    }
    // всё в один буфер; пакеты сортируем по материалу (меньше переключений текстур)
    std::vector<std::pair<int, const Acc*>> order;
    size_t nv = 0, ni = 0;
    for (auto& kv : acc) { order.push_back({std::get<3>(kv.first) * 3 + std::get<4>(kv.first), &kv.second}); nv += kv.second.v.size() / 32; ni += kv.second.i.size(); }
    std::stable_sort(order.begin(), order.end(), [](const std::pair<int, const Acc*>& a, const std::pair<int, const Acc*>& b) { return a.first < b.first; });
    std::vector<uint8_t> V; V.reserve(nv * 32);
    std::vector<uint32_t> I; I.reserve(ni);
    std::map<const Acc*, uint32_t> accStart;
    batches.clear();
    for (auto& o : order) {
        const Acc& A = *o.second;
        uint32_t base = (uint32_t)(V.size() / 32);
        Batch b; b.mat = o.first / 3; b.small = o.first % 3; b.iStart = (uint32_t)I.size(); b.count = (uint32_t)A.i.size();
        memcpy(b.bmin, A.mn, 12); memcpy(b.bmax, A.mx, 12);
        V.insert(V.end(), A.v.begin(), A.v.end());
        for (uint32_t x : A.i) I.push_back(base + x);
        batches.push_back(b);
        accStart[&A] = b.iStart;
    }
    for (auto& r : recs) inst[r.ii].ranges.push_back({accStart[r.a] + (uint32_t)r.s, (uint32_t)r.n});
    acc.clear();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    LOGI("batches: %zu пакетов, %zu вершин, %zu треугольников, %lld ms", batches.size(), nv, ni / 3, (long long)ms);
    pendV.swap(V); pendI.swap(I);
}

void Level::uploadBatches() {
    std::vector<uint8_t> V; std::vector<uint32_t> I; V.swap(pendV); I.swap(pendI);
    glGenVertexArrays(1, &bvao); glBindVertexArray(bvao);
    glGenBuffers(1, &bvbo); glBindBuffer(GL_ARRAY_BUFFER, bvbo);
    glBufferData(GL_ARRAY_BUFFER, V.size(), V.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &bibo); glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, bibo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, I.size() * 4, I.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 32, (void*)0);
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, 32, (void*)16);
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_UNSIGNED_INT_2_10_10_10_REV, GL_TRUE, 32, (void*)20);
    glEnableVertexAttribArray(3); glVertexAttribPointer(3, 2, GL_HALF_FLOAT, GL_FALSE, 32, (void*)24);
    glEnableVertexAttribArray(4); glVertexAttribPointer(4, 4, GL_UNSIGNED_INT_2_10_10_10_REV, GL_TRUE, 32, (void*)12);
    glBindVertexArray(0);
    // буферы карты больше не нужны (она целиком в пакетах)
    if (!inst.empty() && inst[0].merged) {
        Model& mp = models[inst[0].model];
        if (mp.vbo) glDeleteBuffers(1, &mp.vbo);
        if (mp.ibo) glDeleteBuffers(1, &mp.ibo);
        if (mp.vao) glDeleteVertexArrays(1, &mp.vao);
        mp.vbo = mp.ibo = mp.vao = 0;
    }
}

void Level::finish() { finishBatches(); finishCollision(); uploadBatches(); }

void Level::finishBatches() {
    buildBatchesCPU();
    for (auto& md : models) { md.raw.clear(); md.raw.shrink_to_fit(); }
}

void Level::finishCollision() {
    col.build();
    // CPU-копии больше не нужны
    {   // треугольники моделей подвижных экземпляров остаются: World ставит их коробкам (setBoxMesh)
        std::vector<char> keep(models.size(), 0);
        for (auto& in : inst) if (in.dyn && in.model >= 0 && in.model < (int)models.size()) keep[in.model] = 1;
        for (size_t i = 0; i < models.size(); i++) { if (!keep[i]) { models[i].colTris.clear(); models[i].colTris.shrink_to_fit(); } models[i].colMat.clear(); models[i].colMat.shrink_to_fit(); }
    }
    LOGI("props: %zu instances, %zu models, %zu materials; collision %zu tris", propCount(), models.size(), mats.size(), col.triCount());
}

// 2D-текстура по имени с кешем (0 — нет); nm: карта нормалей — DXT5nm (X в альфе) переводится в RG
static GLuint loadTex2D(const Archives& A, std::map<std::string, GLuint>& cache, const std::string& name, int maxSize, bool nm,
                        const char* role = "detail") {
    std::string k = (nm ? "nm:" : "t:") + std::to_string(maxSize) + ":" + lower(name);
    auto it = cache.find(k);
    if (it != cache.end()) return it->second;
    GLuint t = 0;
    std::string p = A.findTexture(lower(name));
    std::vector<uint8_t> d; Image img;
    if (!p.empty() && A.read(p, d) && decodeDDS(d, img, maxSize)) {
        if (nm) {
            size_t N = (size_t)img.w * img.h; double sr = 0;
            for (size_t i = 0; i < N; i += 7) sr += img.rgba[i * 4];
            if (sr / ((N + 6) / 7) > 245) for (size_t i = 0; i < N; i++) img.rgba[i * 4] = img.rgba[i * 4 + 3];
        }
        glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
        glGenerateMipmap(GL_TEXTURE_2D);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    } else LOGI("%s missing: %s", role, name.c_str());
    cache[k] = t;
    return t;
}

float Level::loadStep(const Archives& A, int budgetMs) {
    auto t0 = std::chrono::steady_clock::now();
    while (texDone < (int)texQueue.size()) {
        Material& mt = mats[texQueue[texDone++]];
        const std::string name = lower(mt.diffuse);
        std::string p = name[0] == '#' ? std::string() : A.findTexture(name);
        const bool tga = name[0] != '#' && p.empty();
        if (tga) p = A.findByBase(name, ".tga");
        const std::string key = "diffuse:" + (p.empty() ? name : p);
        auto c = texCache.find(key);
        if (c != texCache.end()) { mt.tex = c->second; }
        else {
            GLuint t = white;
            std::vector<uint8_t> d; Image img;
            if (name[0] == '#') {   // сплошной цвет (вода без текстуры)
                uint32_t px = (uint32_t)strtoul(name.c_str() + 1, nullptr, 16);
                uint8_t rgba[4] = {(uint8_t)(px >> 24), (uint8_t)(px >> 16), (uint8_t)(px >> 8), (uint8_t)px};
                glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            } else if (!p.empty() && A.read(p, d) &&
                       (tga ? decodeTga(d, img.rgba, img.w, img.h) : decodeDDS(d, img, 1024))) {
                if (tga) {
                    img.hasAlpha = d[16] == 32;
                    LOGI("diffuse TGA: %s %dx%d", p.c_str(), img.w, img.h);
                }
                ++diffuseCount;
                if (texUpscale && !mt.blend && !mt.decal && !mt.unlit && mt.alphaRef<=0.f &&
                    p.find("/hud/")==std::string::npos && p.find("/gui/")==std::string::npos &&
                    diffuse2x::apply(img,upscaleBytes)) {
                    if (++upscaleCount<=4 || getenv("HR_AUDIT"))
                        LOGI("diffuse 2x: %s %dx%d -> %dx%d",p.c_str(),img.w/2,img.h/2,img.w,img.h);
                }
                glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
                glGenerateMipmap(GL_TEXTURE_2D);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
                if (diffuseAniso>1.f) glTexParameterf(GL_TEXTURE_2D,0x84FE,diffuseAniso);
            } else LOGI("texture missing: %s (%s) — %s", mt.diffuse.c_str(), mt.name.c_str(), p.empty() ? "нет файла" : "не декодируется");
            texCache[key] = t; mt.tex = t;
        }
        if (mt.tex == white) {
            const std::string fallback = "surface:" + std::to_string(mt.surfaceFallback);
            auto it = texCache.find(fallback);
            if (it == texCache.end()) it = texCache.emplace(fallback, makeSurfaceTexture(mt.surfaceFallback)).first;
            mt.tex = it->second;
        }
        if (!mt.emissive.empty()) {
            // Например, у стрелок терминала um_arrows_2 — список кадров .anim вместо одного DDS.
            const std::string anim = A.findTexture(mt.emissive).empty() ? A.findByBase(mt.emissive, ".anim") : std::string();
            std::vector<uint8_t> data;
            if (!anim.empty() && A.read(anim, data)) {
                auto cfg = parseMat(data);
                std::istringstream names(cfg["Frames"]);
                std::string frame;
                for (int i = 0; i < 32 && names >> frame; ++i) {
                    if (GLuint id = loadTex2D(A, texCache, frame, 512, false, "emissive")) mt.emisFrames.push_back(id);
                }
                float speed = (float)atof(cfg["Speed"].c_str());
                if (speed > 0 && speed <= 60) mt.emisCycles = speed;
                LOGI("emissive anim: %s (%s), %zu frames", anim.c_str(), mt.name.c_str(), mt.emisFrames.size());
            }
            mt.etex = mt.emisFrames.empty() ? loadTex2D(A, texCache, mt.emissive, 512, false, "emissive") : mt.emisFrames[0];
        }
        if (!mt.detail.empty()) mt.dtex = loadTex2D(A, texCache, mt.detail, 256, false);
        if (!mt.detailN.empty()) mt.dntex = loadTex2D(A, texCache, mt.detailN, 256, true);
        if (!mt.envmap.empty()) {   // куб отражения (textures/cube), с кешем по имени
            std::string ck = "cube:" + lower(mt.envmap);
            auto cc = texCache.find(ck);
            if (cc != texCache.end()) mt.envTex = cc->second;
            else {
                GLuint t = 0;
                std::string p = A.findTexture(lower(mt.envmap));
                std::vector<uint8_t> d; Image f[6];
                if (!p.empty() && A.read(p, d) && decodeDDSCube(d, f, 128)) {
                    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_CUBE_MAP, t);
                    for (int i = 0; i < 6; i++)
                        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA8, f[i].w, f[i].h, 0, GL_RGBA, GL_UNSIGNED_BYTE, f[i].rgba.data());
                    glGenerateMipmap(GL_TEXTURE_CUBE_MAP);
                    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
                    glBindTexture(GL_TEXTURE_CUBE_MAP, 0);
                    LOGI("envmap %s: %dx%d (%s)", mt.envmap.c_str(), f[0].w, f[0].h, mt.name.c_str());
                } else LOGI("envmap missing: %s (%s)", mt.envmap.c_str(), mt.name.c_str());
                texCache[ck] = t; mt.envTex = t;
            }
        }
        if (!mt.normal.empty() || !mt.spec.empty()) {
            if (!packMax) {   // размер упаковки по числу разных карт: память телефона
                std::set<std::string> u;
                for (int id : texQueue) if (!mats[id].normal.empty()) u.insert(lower(mats[id].normal));
                packMax = u.size() > 160 ? 256 : 512;
                LOGI("normal maps: %zu unique, pack %d", u.size(), packMax);
                int nd = 0, ndn = 0;
                for (int id : texQueue) { nd += !mats[id].detail.empty(); ndn += !mats[id].detailN.empty(); }
                LOGI("details: цвет %d, нормали %d материалов из %zu", nd, ndn, texQueue.size());
            }
            std::string pk = "pack:" + lower(mt.normal) + "|" + lower(mt.spec);
            auto pc = texCache.find(pk);
            if (pc != texCache.end()) mt.ntex = pc->second;
            else {
                Image in, is; bool hn = false, hs = false;
                std::vector<uint8_t> d;
                if (!mt.normal.empty()) { std::string p = A.findTexture(lower(mt.normal)); hn = !p.empty() && A.read(p, d) && decodeDDS(d, in, packMax); }
                if (!mt.spec.empty()) { std::string p = A.findTexture(lower(mt.spec)); hs = !p.empty() && A.read(p, d) && decodeDDS(d, is, packMax); }
                GLuint t = 0;
                if (hn || hs) {
                    int w = hn ? in.w : is.w, h = hn ? in.h : is.h;
                    // DXT5nm: X в альфе, если красный почти везде 1
                    bool xa = false;
                    if (hn) { double sr = 0; size_t N = (size_t)w * h; for (size_t i = 0; i < N; i += 7) sr += in.rgba[i * 4]; xa = sr / ((N + 6) / 7) > 245; }
                    std::vector<uint8_t> px((size_t)w * h * 4);
                    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                        uint8_t* o = &px[((size_t)y * w + x) * 4];
                        if (hn) { const uint8_t* s = &in.rgba[((size_t)y * w + x) * 4]; o[0] = xa ? s[3] : s[0]; o[1] = s[1]; }
                        else { o[0] = 128; o[1] = 128; }
                        if (hs) {
                            int sx = x * is.w / w, sy = y * is.h / h;
                            const uint8_t* s = &is.rgba[((size_t)sy * is.w + sx) * 4];
                            o[2] = (uint8_t)((s[0] * 77 + s[1] * 150 + s[2] * 29) >> 8); o[3] = s[3];
                        } else { o[2] = hn ? 40 : 0; o[3] = 90; }
                    }
                    glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
                    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
                    glGenerateMipmap(GL_TEXTURE_2D);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
                    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
                }
                texCache[pk] = t; mt.ntex = t;
            }
        }
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (ms > budgetMs) break;
    }
    if (ready() && texReported!=texDone) {
        texReported=texDone;
        LOGI("texture quality: %s diffuse=%d upscale=%s 2x=%d maxSource=%d extraKiB=%zu/%zu aniso=%.1fx requested=%d",
            path.c_str(),diffuseCount,texUpscale?"on":"off",upscaleCount,diffuse2x::limit,
            upscaleBytes/1024,diffuse2x::budget/1024,diffuseAniso,aniso);
    }
    return texQueue.empty() ? 1.f : (float)texDone / texQueue.size();
}

// самые сильные источники, задевающие коробку: вклад ~ яркость * (1 - расстояние/AttenuationEnd)
Level::L4 Level::pick(const float* mn, const float* mx) const {
    L4 r; float best[4] = {0, 0, 0, 0};
    for (size_t i = 0; i < lights.size(); i++) {
        const LevelLight& l = lights[i];
        float reach = l.attE + l.tube, d2 = 0;
        for (int k = 0; k < 3; k++) {
            float v = l.pos[k] < mn[k] ? mn[k] - l.pos[k] : (l.pos[k] > mx[k] ? l.pos[k] - mx[k] : 0);
            d2 += v * v;
        }
        if (d2 >= reach * reach) continue;
        float w = (l.col[0] + l.col[1] + l.col[2]) * (1 - sqrtf(d2) / reach);
        for (int k = 0; k < 4; k++)
            if (w > best[k]) {
                for (int j = 3; j > k; j--) { best[j] = best[j - 1]; r.i[j] = r.i[j - 1]; }
                best[k] = w; r.i[k] = (int16_t)i; break;
            }
    }
    return r;
}

void Level::buildLightLists() {
    lightsDirty = false;
    subLights.clear(); instLights.assign(inst.size(), L4());
    for (auto& b : batches) b.lights = L4();
    if (lights.empty()) return;
    if (!inst.empty()) for (auto& sm : models[inst[0].model].subs) subLights.push_back(pick(sm.bmin, sm.bmax));
    for (auto& b : batches) b.lights = pick(b.bmin, b.bmax);
    for (size_t i = 1; i < inst.size(); i++) {
        float mn[3], mx[3];
        for (int k = 0; k < 3; k++) { mn[k] = inst[i].c[k] - inst[i].r; mx[k] = inst[i].c[k] + inst[i].r; }
        instLights[i] = pick(mn, mx);
    }
    LOGI("lights: %zu источников, списки для %zu кусков и %zu предметов", lights.size(), subLights.size(), inst.size() - 1);
}

void Level::uploadLights(const LightUniforms& u, const L4& l) const {
    float d[5][16];
    memset(d, 0, sizeof d);
    for (int k = 0; k < 4; k++) {
        if (l.i[k] < 0) continue;
        const LevelLight& L = lights[l.i[k]];
        float* a0 = &d[0][k * 4]; a0[0] = L.pos[0]; a0[1] = L.pos[1]; a0[2] = L.pos[2]; a0[3] = L.attE;
        float* a1 = &d[1][k * 4]; a1[0] = L.col[0]; a1[1] = L.col[1]; a1[2] = L.col[2]; a1[3] = L.attS;
        float* a2 = &d[2][k * 4]; a2[0] = L.dir[0]; a2[1] = L.dir[1]; a2[2] = L.dir[2]; a2[3] = L.cosO;
        float* a3 = &d[3][k * 4]; a3[0] = L.axis[0]; a3[1] = L.axis[1]; a3[2] = L.axis[2]; a3[3] = L.tube;
        float* a4 = &d[4][k * 4]; a4[0] = L.cosI; a4[1] = (float)L.type;
    }
    for (int i = 0; i < 5; i++) glUniform4fv(u.L[i], 4, d[i]);
}

void Level::applyArea(const LightUniforms& u, const float* origin, float ambientBoost) const {
    glUniform1f(u.lit, areaSet ? 1.f : 0.f);
    glUniform4f(u.gains, ambientGain, sunGain, emissiveGain, specularGain);
    float z[3] = {0, 0, 0};
    glUniform3fv(u.origin, 1, origin ? origin : z);
    // Scale only the four transient lights. Authored lamps have their own light lists.
    if (lightGain <= 0.f) {
        static constexpr float disabled[16] = {};
        glUniform4fv(u.fl0, 4, disabled); // zero radius skips attenuation in both shader paths
    } else {
        glUniform4fv(u.fl0, 4, &dynP[0][0]);
        if (lightGain == 1.f) glUniform4fv(u.fl1, 4, &dynC[0][0]);
        else {
            float colors[4][4] = {};
            for (int i=0; i<4; ++i) for (int c=0; c<3; ++c) colors[i][c] = dynC[i][c] * lightGain;
            glUniform4fv(u.fl1, 4, &colors[0][0]);
        }
        if (u.fl2 >= 0) glUniform4fv(u.fl2, 4, &dynD[0][0]);
    }
    if (!areaSet) return;
    // Pre-scale zone colors on the CPU, once per draw group instead of per fragment.
    glUniform3f(u.amb, (area.ambient[0]+ambientBoost*.85f)*ambientGain,
                (area.ambient[1]+ambientBoost*.95f)*ambientGain, (area.ambient[2]+ambientBoost)*ambientGain);
    glUniform3f(u.sun, area.sun[0]*sunGain, area.sun[1]*sunGain, area.sun[2]*sunGain);
    glUniform3f(u.sun2, area.sun2[0]*sunGain, area.sun2[1]*sunGain, area.sun2[2]*sunGain);
    glUniform3fv(u.sunDir, 1, area.sunDir);
    if (u.shOn >= 0) glUniform1f(u.shOn, shOk && sunShadows ? 1.f : 0.f);
    if (shOk && sunShadows) {
        if (u.sunVP >= 0) glUniformMatrix4fv(u.sunVP, 1, GL_FALSE, shMat);
        glActiveTexture(GL_TEXTURE7); glBindTexture(GL_TEXTURE_2D, shTex); glActiveTexture(GL_TEXTURE0);
    }
    if (postGrade) glUniform3f(u.img, 1.f, 1.f, 1.f); else glUniform3f(u.img, area.contrast, area.gamma, area.saturation);
    if (u.satC >= 0) { if (postGrade) glUniform3f(u.satC, 1.f, 1.f, 1.f); else glUniform3fv(u.satC, 1, area.satColor); }
}

void Level::applyLightsAt(const LightUniforms& u, const float* c, float r) const {
    if (!areaSet) return;
    float mn[3] = {c[0] - r, c[1] - r, c[2] - r}, mx[3] = {c[0] + r, c[1] + r, c[2] + r};
    uploadLights(u, pick(mn, mx));
}

static bool boxVisible(const float planes[6][4], const float* mn, const float* mx) {
    for (int i = 0; i < 6; i++) {
        const float* p = planes[i];
        float x = p[0] >= 0 ? mx[0] : mn[0], y = p[1] >= 0 ? mx[1] : mn[1], z = p[2] >= 0 ? mx[2] : mn[2];
        if (p[0] * x + p[1] * y + p[2] * z + p[3] < 0) return false;
    }
    return true;
}
static bool sphereVisible(const float planes[6][4], const float* c, float r) {
    for (int i = 0; i < 6; i++) if (planes[i][0] * c[0] + planes[i][1] * c[1] + planes[i][2] * c[2] + planes[i][3] < -r) return false;
    return true;
}

bool Level::hasCableStrip(int id) const {
    if (id < 0 || id >= (int)inst.size() || inst[id].cable < 0 || inst[id].merged) return false;
    for (const auto& sub : models[inst[id].model].subs) {
        const auto& mt = mats[sub.mat];
        if (mt.cableStrip && !mt.skip && mt.etex && mt.tex) return true;
    }
    return false;
}

void Level::bindMat(const Material& mt) {
    glBindTexture(GL_TEXTURE_2D, mt.tex);
    const bool useMask = mt.ntex && !mt.spec.empty() && mt.envTex && envMaps;
    if (mt.ntex && (normalMaps || useMask)) { glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, mt.ntex); glActiveTexture(GL_TEXTURE0); }
    glUniform1f(uHasN, mt.ntex && normalMaps ? 1.f : 0.f);
    if (mt.etex) {
        GLuint frame = mt.etex;
        if (mt.emisFrames.size() > 1) {
            const float cycles = matTime * mt.emisCycles;
            frame = mt.emisFrames[(size_t)((cycles - floorf(cycles)) * mt.emisFrames.size()) % mt.emisFrames.size()];
        }
        glActiveTexture(GL_TEXTURE2); glBindTexture(GL_TEXTURE_2D, frame); glActiveTexture(GL_TEXTURE0);
    }
    glUniform4f(uEm, mt.emisMul[0], mt.emisMul[1], mt.emisMul[2], mt.etex ? 1.f : 0.f);
    glUniform4fv(uFres, 1, mt.fres);
    glUniform4fv(uBaseUV, 1, mt.baseUV);
    if (mt.emisUVOn) glUniform4fv(uEmUV, 1, mt.emisUV); else glUniform4f(uEmUV, mt.baseUV[0], mt.baseUV[1], mt.baseUV[2], mt.baseUV[3]);
    // z: маска отражения из альфы карты бликов (как specularMask.a); без карты бликов — 1
    glUniform4f(uMatK, mt.specMul, mt.unlit ? 1.f : 0.f, useMask ? 1.f : 0.f, mt.envColored ? 1.f : 0.f);
    {   // детали: цвет — всегда, нормаль — с настройкой карт нормалей
        bool dd = mt.dtex && details, dn = mt.dntex && normalMaps && details;
        if (dd) { glActiveTexture(GL_TEXTURE4); glBindTexture(GL_TEXTURE_2D, mt.dtex); }
        if (dn) { glActiveTexture(GL_TEXTURE5); glBindTexture(GL_TEXTURE_2D, mt.dntex); }
        glActiveTexture(GL_TEXTURE0);
        bool ground = mt.rainSurface && !mt.blend && !mt.decal && !mt.unlit && mt.alphaRef <= 0.f && !mt.etex;
        glUniform4f(uDetK, dd ? 1.f : 0.f, dn ? 1.f : 0.f, mt.detNScale, ground ? 1.f : 0.f);
        glUniform4fv(uDetUV, 1, mt.detUV);
    }
    if (mt.envTex && envMaps) {
        glActiveTexture(GL_TEXTURE3); glBindTexture(GL_TEXTURE_CUBE_MAP, mt.envTex); glActiveTexture(GL_TEXTURE0);
        glUniform4f(uEnvK, mt.envK[0] * envMul, mt.envK[1], mt.envK[2], envDbg ? 2.f : 1.f);
    } else glUniform4f(uEnvK, 0, 0, 1, envDbg ? -1.f : 0.f);
}

static int dbgInstDraws = 0, dbgInstTris = 0, dbgDynTris = 0;
void Level::draw(const float* viewProj, const float* camPos, const float planes[6][4], int& drawn, int& tris) {
    glUseProgram(prog);
    glUniformMatrix4fv(uVP, 1, GL_FALSE, viewProj);
    glUniform3fv(uCam, 1, camPos);
    glUniform3fv(uFog, 1, fogColor);
    glUniform1f(uFogD, fogD());
    glUniform1f(uFogM, fogMax);
    glUniform1i(uTex, 0);
    glUniform1i(uNrm, 1);
    glUniform1i(uEmT, 2);
    glUniform1i(uEnv, 3);
    glUniform1i(uDet, 4); glUniform1i(uDetN, 5);
    glUniform1i(uWetEnv, 6);  // samplerCube не должен делить юнит с sampler2D, даже при выключенных лужах
    const bool wetReflect = wetness > 0 && envMaps && !envDbg && reflectGain > 0;
    if (wetReflect && wetEnvChecked != texDone) {
        // Куб, используемый наибольшим числом треугольников базовой геометрии уровня.
        // Отдельные предметы не должны задавать окружение для всей карты.
        wetEnvChecked = texDone;
        wetEnv = 0;
        std::map<GLuint, size_t> weight;
        size_t best = 0;
        if (!models.empty()) for (const SubMesh& sm : models.front().subs) {
            const Material& mt = mats[sm.mat];
            if (!mt.envTex || mt.skip || mt.unlit || mt.decal) continue;
            size_t score = (weight[mt.envTex] += sm.triCount);
            if (score > best) { best = score; wetEnv = mt.envTex; }
        }
        LOGI("wet: level cube %u, %zu tris", wetEnv, best);
    }
    if (wetReflect && wetEnv) {
        glActiveTexture(GL_TEXTURE6);
        glBindTexture(GL_TEXTURE_CUBE_MAP, wetEnv);
    }
    const bool cheap=lowCostWet && wetReflect;
    if (cheap!=lowWetActive) {
        lowWetActive=cheap;
        LOGI("wet: low-cost %s, wetness %.2f, level cube %u",cheap?"on":"off",wetness,wetEnv);
    }
    glUniform1i(uLowWet,cheap ? 1:0);
    glUniform4f(uWet, envDbg || (lowCostWet && !wetReflect) ? 0.f : wetness,
        ripple, envMaps ? reflectGain : 0.f, wetReflect && wetEnv ? 1.f : 0.f);
    glUniform1f(uTime, matTime);
    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_CULL_FACE);
    if (lightsDirty || instLights.size() != inst.size()) buildLightLists();
    bool lit = areaSet;
    applyArea(lu, nullptr);
    L4 none, curL; bool first = true;
    uploadLights(lu, none);
    drawn = tris = 0;
    for (int pass = 0; pass < 2; pass++) {   // 0 — непрозрачное, 1 — стекло
        if (pass == 1) { glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); glDepthMask(GL_FALSE); }
        else { glDisable(GL_BLEND); glDepthMask(GL_TRUE); }
        if (!batches.empty()) {
            float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            glUniformMatrix4fv(uModel, 1, GL_FALSE, I);
            glBindVertexArray(bvao);
            int cur = -1;
            for (const Batch& b : batches) {
                const Material& mt = mats[b.mat];
                if ((int)mt.blend != pass) continue;
                if (b.small) {   // мелочь вдали не рисуем
                    float d2 = 0;
                    for (int k = 0; k < 3; k++) { float v = camPos[k] < b.bmin[k] ? b.bmin[k] - camPos[k] : (camPos[k] > b.bmax[k] ? camPos[k] - b.bmax[k] : 0); d2 += v * v; }
                    float lim = (b.small == 2 ? 34.f : 58.f) * drawDist;   // мелочь и физ. предметы вдали (в тумане почти не видны)
                    if (d2 > lim * lim) continue;
                }
                if (!boxVisible(planes, b.bmin, b.bmax)) continue;
                if (lit && (first || b.lights != curL)) { uploadLights(lu, b.lights); curL = b.lights; first = false; }
                if (b.mat != cur) {
                    cur = b.mat;
                    bindMat(mt);
                    glUniform1f(uAlpha, mt.alphaRef);
                    glUniform1f(uBlendA, mt.blend ? (mt.decal ? 1.f : 0.45f) : 0.f);
                    if (mt.decal) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.f, -4.f); } else glDisable(GL_POLYGON_OFFSET_FILL);
                }
                glDrawElements(GL_TRIANGLES, (GLsizei)b.count, GL_UNSIGNED_INT, (void*)(uintptr_t)(b.iStart * 4ull));
                drawn++; tris += (int)(b.count / 3);
            }
        }
        for (size_t ii = 0; ii < inst.size(); ii++) {
            const Instance& in = inst[ii];
            if (in.hidden || in.merged) continue;
            if (ii > 0) {
                if (!sphereVisible(planes, in.c, in.r)) continue;
                float dx = in.c[0] - camPos[0], dy = in.c[1] - camPos[1], dz = in.c[2] - camPos[2];
                float d2 = dx * dx + dy * dy + dz * dz;
                if (in.r < 1.5f && d2 > 120.f * 120.f * drawDist * drawDist) continue;   // мелочь вдали не рисуем
                if (in.dyn && in.r < 2.5f && d2 > 42.f * 42.f * drawDist * drawDist) continue;   // физ. предметы (бочки, ящики) — ближе
            }
            const Model& md = models[in.model];
            glUniformMatrix4fv(uModel, 1, GL_FALSE, in.m);
            if (lit && ii > 0) {
                const L4& want = ii < instLights.size() ? instLights[ii] : none;
                if (first || want != curL) { uploadLights(lu, want); curL = want; first = false; }
            }
            glBindVertexArray(md.vao);
            int cur = -1;
            for (size_t si = 0; si < md.subs.size(); si++) {
                const SubMesh& s = md.subs[si];
                const Material& mt = mats[s.mat];
                if (mt.skip || (int)mt.blend != pass) continue;
                if (in.wagon>=0) glUniformMatrix4fv(uModel,1,GL_FALSE,
                    s.rigidNode>=0 ? wagons[in.wagon].matrices[s.rigidNode] : in.m);
                const CableSurface* strip = mt.cableStrip && in.cable >= 0 ? &cables[in.cable] : nullptr;
                if (strip && !in.powered && strip->idle <= 0.f) continue;
                if (ii == 0 && !boxVisible(planes, s.bmin, s.bmax)) continue;
                if (lit && ii == 0) {
                    const L4& want = si < subLights.size() ? subLights[si] : none;
                    if (first || want != curL) { uploadLights(lu, want); curL = want; first = false; }
                }
                if (s.mat != cur) {
                    cur = s.mat;
                    bindMat(mt);
                    if (strip) {
                        // Keep diffuse alpha and blue emission in phase. Direction
                        // and rate vary even between two feeds on the same panel.
                        const float* uv = in.powered ? strip->on : strip->off;
                        const float gain = in.powered ? strip->glow : strip->idle;
                        glUniform4fv(uBaseUV, 1, uv);
                        glUniform4fv(uEmUV, 1, uv);
                        glUniform4f(uEm, gain*mt.emisMul[0], gain*mt.emisMul[1],
                                    gain*mt.emisMul[2], mt.etex ? 1.f : 0.f);
                    } else if (!in.powered) glUniform4f(uEm, 0, 0, 0, 0);
                    glUniform1f(uAlpha, mt.alphaRef);
                    glUniform1f(uBlendA, mt.blend ? (mt.decal ? 1.f : 0.45f) : 0.f);
                    if (mt.decal) { glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(-1.f, -4.f); } else glDisable(GL_POLYGON_OFFSET_FILL);
                }
                glDrawElementsBaseVertex(GL_TRIANGLES, (GLsizei)s.triCount * 3, GL_UNSIGNED_SHORT,
                                         (void*)(uintptr_t)(s.iStart * 2), (GLint)s.vStart);
                drawn++; tris += (int)s.triCount;
                if (pass == 0) { dbgInstDraws++; dbgInstTris += s.triCount; if (in.dyn) dbgDynTris += s.triCount; }
            }
        }
    }
    dbgInstDraws = dbgInstTris = dbgDynTris = 0;
    glDepthMask(GL_TRUE); glDisable(GL_BLEND); glDisable(GL_POLYGON_OFFSET_FILL);
    glBindVertexArray(0);
}


// ---- тень солнца (в оригинале — каскадные тени направленного света) ----
static const char* SHVS = R"(#version 300 es
layout(location=0) in vec3 aPos; layout(location=3) in vec2 aUV;
uniform mat4 uVP, uModel; out vec2 vUV;
void main(){ vUV = aUV; gl_Position = uVP * (uModel * vec4(aPos, 1.0)); })";
static const char* SHFS = R"(#version 300 es
precision mediump float;
in vec2 vUV; uniform sampler2D uTex; uniform float uAlpha; out vec4 o;
void main(){ if (uAlpha > 0.0 && texture(uTex, vUV).a < uAlpha) discard; o = vec4(1.0); })";

static void shMat4Mul(const float* a, const float* b, float* r) {   // r = a * b (по столбцам)
    for (int c = 0; c < 4; c++) for (int rr = 0; rr < 4; rr++) {
        float v = 0; for (int k = 0; k < 4; k++) v += a[k * 4 + rr] * b[c * 4 + k]; r[c * 4 + rr] = v;
    }
}
static void shPlanesFromVP(const float* m, float pl[6][4]) {
    for (int i = 0; i < 3; i++) for (int sgn = 0; sgn < 2; sgn++) {
        float* p = pl[i * 2 + sgn]; float s = sgn ? -1.f : 1.f;
        for (int k = 0; k < 4; k++) p[k] = m[k * 4 + 3] + s * m[k * 4 + i];
    }
}

void Level::updateSunShadow(const float* cam) {
    const float R = shadowMode == 1 ? 100.f : shadowMode == 3 ? 90.f : 200.f, DEPTH = 350.f;
    const int N = shadowMode == 1 ? 1024 : 2048;
    if (shadowFailed == shadowMode) { shOk = false; return; }
    if (!sunShadows || !areaSet || sunGain <= 0.f) { shOk = false; return; }
    if (area.sun[0] + area.sun[1] + area.sun[2] < 0.05f || area.sunDir[2] < 0.05f) { shOk = false; return; }   // солнца нет или под горизонтом
    float dx = cam[0] - shCenter[0], dy = cam[1] - shCenter[1], dz = cam[2] - shCenter[2];
    // Keep a static map until the sun or frustum changes. Rate-limit updates
    // for moving scene instances, independently of the refresh rate.
    bool dynamic = shadowMode == 3;
    float delta = matTime - shadowTime;
    if (shadowBuilt == shadowMode && shOk && dx*dx+dy*dy+dz*dz < R*R*.0625f) {
        float shift = 0.f;
        for (int k = 0; k < 3; k++) shift += fabsf(shadowSun[k]-area.sunDir[k]);
        if (shift < .01f && (!dynamic || !shadowDirty || (delta >= 0 && delta < 1.f/15))) return;
    }
    if (shadowMode != shadowBuilt) {
        if (shTex) glDeleteTextures(1,&shTex);
        if (shFbo) glDeleteFramebuffers(1,&shFbo);
        shTex = shFbo = 0; shOk = false;
        shadowBuilt = shadowMode;
    }
    if (!shProg) {
        shProg = compileProgram(SHVS, SHFS);
        if (!shProg) { shadowFailed = shadowMode; shOk = false; return; }
        shVP = glGetUniformLocation(shProg, "uVP"); shModel = glGetUniformLocation(shProg, "uModel"); shAlpha = glGetUniformLocation(shProg, "uAlpha");
        glUseProgram(shProg); glUniform1i(glGetUniformLocation(shProg, "uTex"), 0);
    }
    if (!shTex) {
        GLint saved = 0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &saved);
        glGenTextures(1, &shTex); glBindTexture(GL_TEXTURE_2D, shTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, N, N, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
        glGenFramebuffers(1, &shFbo); glBindFramebuffer(GL_FRAMEBUFFER, shFbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shTex, 0);
        GLenum none = GL_NONE; glDrawBuffers(1, &none); glReadBuffer(GL_NONE);
        GLenum st = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)saved);
        if (st != GL_FRAMEBUFFER_COMPLETE) { LOGI("тень солнца: FBO не готов (%x)", st); shadowFailed = shadowMode; shOk = false; return; }
    }
    // центр — с шагом в тексель (меньше дрожания краёв), камера тени смотрит от солнца
    float texel = 2 * R / N;
    float c[3] = {floorf(cam[0] / texel) * texel, floorf(cam[1] / texel) * texel, cam[2]};
    float f[3] = {-area.sunDir[0], -area.sunDir[1], -area.sunDir[2]};
    float fl = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]); for (float& v : f) v /= fl;
    float up[3] = {0, 1, 0}; if (fabsf(f[1]) > 0.9f) { up[0] = 1; up[1] = 0; }
    float r[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
    float rl = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]); for (float& v : r) v /= rl;
    float u[3] = {r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]};
    float eye[3]; for (int k = 0; k < 3; k++) eye[k] = c[k] - f[k] * DEPTH * 0.5f;
    float V[16] = {r[0], u[0], -f[0], 0, r[1], u[1], -f[1], 0, r[2], u[2], -f[2], 0,
                   -(r[0] * eye[0] + r[1] * eye[1] + r[2] * eye[2]), -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]), (f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2]), 1};
    float P[16] = {1 / R, 0, 0, 0, 0, 1 / R, 0, 0, 0, 0, -2 / DEPTH, 0, 0, 0, -1, 1};   // орто: near 0, far DEPTH
    shMat4Mul(P, V, shMat);
    float pl[6][4]; shPlanesFromVP(shMat, pl);
    GLint vp[4]; glGetIntegerv(GL_VIEWPORT, vp);
    GLint prevFbo = 0; glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prevFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, shFbo);
    glViewport(0, 0, N, N);
    glDepthMask(GL_TRUE); glEnable(GL_DEPTH_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_POLYGON_OFFSET_FILL); glPolygonOffset(2.f, 4.f);
    glUseProgram(shProg);
    glUniformMatrix4fv(shVP, 1, GL_FALSE, shMat);
    glActiveTexture(GL_TEXTURE0);
    int nd = 0;
    if (!batches.empty()) {
        float I[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        glUniformMatrix4fv(shModel, 1, GL_FALSE, I);
        glBindVertexArray(bvao);
        int cur = -1;
        for (const Batch& b : batches) {
            const Material& mt = mats[b.mat];
            if (mt.blend || mt.skip || mt.unlit || (b.small == 2 && !dynamic)) continue;
            if (!boxVisible(pl, b.bmin, b.bmax)) continue;
            if (b.mat != cur) { cur = b.mat; glBindTexture(GL_TEXTURE_2D, mt.tex); glUniform1f(shAlpha, mt.alphaRef); }
            glDrawElements(GL_TRIANGLES, (GLsizei)b.count, GL_UNSIGNED_INT, (void*)(uintptr_t)(b.iStart * 4ull));
            nd++;
        }
    }
    for (size_t ii = 0; ii < inst.size(); ii++) {
        const Instance& in = inst[ii];
        if (in.hidden || in.merged || (in.dyn && !dynamic)) continue;
        if (ii > 0 && !sphereVisible(pl, in.c, in.r)) continue;
        const Model& md = models[in.model];
        glUniformMatrix4fv(shModel, 1, GL_FALSE, in.m);
        glBindVertexArray(md.vao);
        int cur = -1;
        for (const SubMesh& sm : md.subs) {
            const Material& mt = mats[sm.mat];
            if (mt.skip || mt.blend || mt.unlit) continue;
            if (ii == 0 && !boxVisible(pl, sm.bmin, sm.bmax)) continue;
            if (in.wagon>=0) glUniformMatrix4fv(shModel,1,GL_FALSE,
                sm.rigidNode>=0 ? wagons[in.wagon].matrices[sm.rigidNode] : in.m);
            if (sm.mat != cur) { cur = sm.mat; glBindTexture(GL_TEXTURE_2D, mt.tex); glUniform1f(shAlpha, mt.alphaRef); }
            glDrawElementsBaseVertex(GL_TRIANGLES, (GLsizei)sm.triCount * 3, GL_UNSIGNED_SHORT, (void*)(uintptr_t)(sm.iStart * 2), (GLint)sm.vStart);
            nd++;
        }
    }
    glBindVertexArray(0);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prevFbo);
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    memcpy(shCenter, cam, 12);
    memcpy(shadowSun, area.sunDir, 12);
    shadowDirty = false; shadowTime = matTime;
    if (!shOk) LOGI("тень солнца: карта %d, радиус %.0f м, %d вызовов", N, R, nd);
    shOk = true;
}

static const char* FLVS = R"(#version 300 es
layout(location=0) in vec3 aP; layout(location=1) in vec2 aUV; layout(location=2) in vec4 aC;
uniform mat4 uVP; out vec2 vUV; out vec4 vC;
void main(){ vUV = aUV; vC = aC; gl_Position = uVP * vec4(aP, 1.0); })";
static const char* FLFS = R"(#version 300 es
precision mediump float;
in vec2 vUV; in vec4 vC; uniform sampler2D uTex; uniform float uAdd; out vec4 o;
// flare.hlsl: BLEND_MODE_ADD — tex * Color * ColorIntensity (HDR_ENCODE 0.25 снимает тонмаппинг), иначе альфа * интенсивность
void main(){ vec4 t = texture(uTex, vUV);
  if (uAdd > 0.5) o = vec4(t.rgb * vC.rgb * vC.a, 0.0); else o = vec4(t.rgb * vC.rgb, clamp(t.a * vC.a, 0.0, 1.0)); })";

int Level::addFlare(const Archives& A, const std::string& texName, const float* pos, float size, const float* col, float minD, float maxD, int instId) {
    if (texName.empty() || size <= 0 || instId < 0 || instId >= (int)inst.size()) return -1;
    const Instance& fixture = inst[instId];
    float distance2 = 0.f;
    for (int k = 0; k < 3; ++k) {
        const float delta = pos[k] - fixture.c[k];
        distance2 += delta * delta;
    }
    const float maxOffset = fixture.r + 0.3f;
    if (distance2 > maxOffset * maxOffset) return -1;
    const float* m = fixture.m;
    const float d[3] = {pos[0] - m[12], pos[1] - m[13], pos[2] - m[14]};
    const float a[3] = {m[5]*m[10]-m[6]*m[9], m[6]*m[8]-m[4]*m[10], m[4]*m[9]-m[5]*m[8]};
    const float b[3] = {m[9]*m[2]-m[10]*m[1], m[10]*m[0]-m[8]*m[2], m[8]*m[1]-m[9]*m[0]};
    const float c0[3] = {m[1]*m[6]-m[2]*m[5], m[2]*m[4]-m[0]*m[6], m[0]*m[5]-m[1]*m[4]};
    const float det = m[0]*a[0] + m[1]*a[1] + m[2]*a[2];
    if (fabsf(det) < 1e-8f) return -1;
    std::string key = "flare:" + lower(texName);
    GLuint t = 0;
    auto c = texCache.find(key);
    if (c != texCache.end()) t = c->second;
    else {
        std::string p = A.findTexture(lower(texName));
        std::vector<uint8_t> d; Image img;
        if (!p.empty() && A.read(p, d) && decodeDDS(d, img, 256)) {
            glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t);
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, img.w, img.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, img.rgba.data());
            glGenerateMipmap(GL_TEXTURE_2D);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        } else LOGI("flare texture missing: %s", texName.c_str());
        texCache[key] = t;
    }
    if (!t) return -1;
    Flare f; memcpy(f.pos, pos, 12); f.size = size; memcpy(f.col, col, 12); f.minD = minD; f.maxD = maxD; f.tex = t; f.inst = instId;
    const float* inverseRows[3] = {a, b, c0};
    for (int k = 0; k < 3; ++k) {
        const float* row = inverseRows[k];
        f.localPos[k] = (d[0] * row[0] + d[1] * row[1] + d[2] * row[2]) / det;
    }
    flares.push_back(f);
    return (int)flares.size() - 1;
}

static inline float flSstep(float a, float b, float x) {
    if (b <= a) return x >= a ? 1.f : 0.f;
    float t = std::min(1.f, std::max(0.f, (x - a) / (b - a)));
    return t * t * (3 - 2 * t);
}

void Level::drawFlares(const float* VP, const float* cam, const float* R, const float* U) {
    if (flares.empty()) return;
    if (!flProg) {
        flProg = compileProgram(FLVS, FLFS);
        flVP = glGetUniformLocation(flProg, "uVP");
        flAdd = glGetUniformLocation(flProg, "uAdd");
        glUseProgram(flProg); glUniform1i(glGetUniformLocation(flProg, "uTex"), 0);
        glGenVertexArrays(1, &flVao); glBindVertexArray(flVao);
        glGenBuffers(1, &flVbo); glBindBuffer(GL_ARRAY_BUFFER, flVbo);
        glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 36, (void*)0);
        glEnableVertexAttribArray(1); glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 36, (void*)12);
        glEnableVertexAttribArray(2); glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 36, (void*)20);
        glBindVertexArray(0);
        // аддитивные первыми, внутри — по текстуре (меньше переключений)
        std::sort(flares.begin(), flares.end(), [](const Flare& a, const Flare& b) { return a.add != b.add ? a.add : a.tex < b.tex; });
    }
    for (Flare& flare : flares) {
        if (!flare.off && !inst[flare.inst].hidden) xform(inst[flare.inst].m, flare.localPos, flare.pos);
    }
    // время кадра (в VR второй глаз — dt 0): плавное появление/исчезновение по OcclusionFadeSpeed
    float dt = flareT < 0 ? 0.f : matTime - flareT;
    if (dt < 0 || dt > 0.5f) dt = 0.f;
    bool first = flareT < 0;
    flareT = matTime;
    // видимость центра лампы (OcclusionSizeInPixels > 0): луч камера -> ореол по коллизии, по кругу до 40 лучей за кадр
    if (dt > 0 || first) {
        size_t n = flares.size(), budget = first ? n : 40;
        for (size_t k = 0; k < n && budget; k++) {
            Flare& f = flares[flareOccI = (flareOccI + 1) % n];
            if (f.occl <= 0 || f.off || inst[f.inst].hidden) continue;
            float d[3] = {f.pos[0] - cam[0], f.pos[1] - cam[1], f.pos[2] - cam[2]};
            float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (dist > f.maxD || dist < 0.05f) continue;
            budget--;
            for (float& v : d) v /= dist;
            float margin = std::min(1.f, std::max(0.3f, std::min(f.size, f.sizeY) * 0.3f));   // корпус самой лампы не заслоняет
            float t;
            f.visTarget = !(dist > margin && col.rayStatic(cam, d, dist - margin, t));
            if (first) f.vis = f.visTarget ? 1.f : 0.f;
        }
    }
    static std::vector<float> V; V.clear();
    struct Run { GLuint tex; bool add; int first, count; };
    static std::vector<Run> runs; runs.clear();
    float fw[3] = {U[1] * R[2] - U[2] * R[1], U[2] * R[0] - U[0] * R[2], U[0] * R[1] - U[1] * R[0]};   // вперёд
    for (Flare& f : flares) {
        if (f.occl > 0) {
            float k = std::min(1.f, dt * 60.f * std::max(0.02f, f.occSpeed));
            f.vis += ((f.visTarget ? 1.f : 0.f) - f.vis) * k;
        }
        float d[3] = {f.pos[0] - cam[0], f.pos[1] - cam[1], f.pos[2] - cam[2]};
        float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (dist > f.maxD || dist < 1e-3f) continue;
        if (f.off || f.inst < 0 || f.inst >= (int)inst.size() || inst[f.inst].hidden) continue;   // лампа скрыта или разбита
        if (d[0] * fw[0] + d[1] * fw[1] + d[2] * fw[2] < -std::max(f.size, f.sizeY)) continue;   // позади камеры
        // Min/MaxDistance Begin/End
        float a = flSstep(f.minD, f.minE, dist) * (1.f - flSstep(f.maxB, f.maxD, dist));
        // MaxAngleBegin/End — угол между осью Z ореола и направлением на камеру (90/90 — без ограничения)
        if (f.angE < 89.9f) {
            float c = -(d[0] * f.dir[0] + d[1] * f.dir[1] + d[2] * f.dir[2]) / dist;
            float ang = acosf(std::max(-1.f, std::min(1.f, c))) * 57.2958f;
            a *= 1.f - flSstep(f.angB, f.angE, ang);
        }
        // MaxScreenCenterOffBegin/End — гаснет к краю экрана (2 — без ограничения)
        if (f.scrE < 1.99f) {
            float cx = VP[0] * f.pos[0] + VP[4] * f.pos[1] + VP[8] * f.pos[2] + VP[12];
            float cy = VP[1] * f.pos[0] + VP[5] * f.pos[1] + VP[9] * f.pos[2] + VP[13];
            float cw = VP[3] * f.pos[0] + VP[7] * f.pos[1] + VP[11] * f.pos[2] + VP[15];
            if (cw > 1e-3f) { float off = sqrtf(cx * cx + cy * cy) / cw; a *= 1.f - flSstep(f.scrB, f.scrE, off); }
        }
        if (f.occl > 0) a *= f.vis;
        if (a <= 0.01f) continue;
        // CameraOffset: сдвиг к камере (выходит из корпуса лампы и стены); видимый размер сохраняем
        float pull = std::max(-dist, std::min(f.camOff, dist * 0.85f));
        float sc = (dist - pull) / dist;
        float hx = std::min(f.size * 0.5f, 0.28f) * sc, hy = std::min(f.sizeY * 0.5f, 0.28f) * sc;
        float c[3]; for (int k = 0; k < 3; k++) c[k] = f.pos[k] - d[k] / dist * pull;
        float cr = cosf(f.rot), sr = sinf(f.rot);
        float r2[3], u2[3]; for (int k = 0; k < 3; k++) { r2[k] = R[k] * cr + U[k] * sr; u2[k] = U[k] * cr - R[k] * sr; }
        if (runs.empty() || runs.back().tex != f.tex || runs.back().add != f.add) runs.push_back({f.tex, f.add, (int)(V.size() / 9), 0});
        const float cu[6][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, -1}, {1, 1}, {-1, 1}};
        for (auto& q : cu) {
            for (int k = 0; k < 3; k++) V.push_back(c[k] + r2[k] * q[0] * hx + u2[k] * q[1] * hy);
            V.push_back(q[0] * 0.5f + 0.5f); V.push_back(0.5f - q[1] * 0.5f);
            V.push_back(f.col[0]); V.push_back(f.col[1]); V.push_back(f.col[2]); V.push_back(a);
        }
        runs.back().count += 6;
    }
    if (runs.empty()) return;
    glUseProgram(flProg);
    glUniformMatrix4fv(flVP, 1, GL_FALSE, VP);
    glBindVertexArray(flVao); glBindBuffer(GL_ARRAY_BUFFER, flVbo);
    glBufferData(GL_ARRAY_BUFFER, V.size() * 4, V.data(), GL_STREAM_DRAW);
    glEnable(GL_BLEND);
    glEnable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glDisable(GL_CULL_FACE);
    glActiveTexture(GL_TEXTURE0);
    int mode = -1;
    for (auto& r : runs) {
        if (mode != (int)r.add) {
            mode = r.add;
            if (r.add) glBlendFunc(GL_ONE, GL_ONE); else glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glUniform1f(flAdd, r.add ? 1.f : 0.f);
        }
        glBindTexture(GL_TEXTURE_2D, r.tex); glDrawArrays(GL_TRIANGLES, r.first, r.count);
    }
    glBindVertexArray(0);
    glDepthMask(GL_TRUE); glDisable(GL_BLEND);
}

void Level::destroy() {
    if (shProg) glDeleteProgram(shProg);
    if (shTex) glDeleteTextures(1, &shTex);
    if (shFbo) glDeleteFramebuffers(1, &shFbo);
    if (flProg) glDeleteProgram(flProg);
    if (flVbo) glDeleteBuffers(1, &flVbo);
    if (flVao) glDeleteVertexArrays(1, &flVao);
    if (bvbo) glDeleteBuffers(1, &bvbo);
    if (bibo) glDeleteBuffers(1, &bibo);
    if (bvao) glDeleteVertexArrays(1, &bvao);
    for (auto& kv : texCache) if (kv.second && kv.second != white) glDeleteTextures(1, &kv.second);
    if (white) glDeleteTextures(1, &white);
    for (auto& md : models) {
        if (md.vbo) glDeleteBuffers(1, &md.vbo);
        if (md.ibo) glDeleteBuffers(1, &md.ibo);
        if (md.vao) glDeleteVertexArrays(1, &md.vao);
    }
    if (prog) glDeleteProgram(prog);
    *this = Level();
}
