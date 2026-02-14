#version 450 core

layout(location = 0) out vec4 FragColor;

layout(location = 0) uniform dvec2 iResolution;
layout(location = 1) uniform double iTime;
layout(location = 2) uniform dvec2 iCenter;
layout(location = 3) uniform double iZoom;
layout(location = 4) uniform int   iMaxIter;

// ------------------- Inside tests -------------------
bool insideCardioidOrBulb(double cx, double cy)
{
    double x1 = cx + 1.0;
    double y2 = cy * cy;
    if (x1 * x1 + y2 <= 0.0625) return true;

    double x = cx - 0.25;
    double q = x * x + y2;
    if (q * (q + x) <= 0.25 * y2) return true;

    return false;
}

// ------------------- Coloring like your shader -------------------
// Constants from your code
#define M_PI 3.1415926535897932384626433832795

const float sqrBailoutRadius = 1.0e30;   // same as your shader
const float IterNorm = 256.0;            // same as your "Iter"
const vec3  abcVec   = vec3(105.0, 125.0, 5.0);
const float rmaj     = 122.0;
const float rmin     = 317.0;
const float g_deg    = 33.0;
const float h_deg    = -33.0;
const float q_deg    = 28.79;
const float vK       = 1.0 / log(2.0);
const float dens     = 25.0;
const float disp     = 315.0;

// Precompute as much as possible (compiler usually constant-folds this)
const float g = g_deg * float(M_PI) / 180.0;
const float h = h_deg * float(M_PI) / 180.0;
const float q = q_deg * float(M_PI) / 180.0;

const vec3 uvwVec = vec3(cos(g) * cos(h),
                         cos(g) * sin(h),
                         sin(g));

// Build v1/v2 exactly like your shader, but as const so it can fold.
const vec3 v1_base = normalize(vec3(-abcVec.xy,
                    (abcVec.x * uvwVec.x + abcVec.y * uvwVec.y) / uvwVec.z));

const vec3 v2_base = vec3(uvwVec.y*v1_base.z - uvwVec.z*v1_base.y,
                          uvwVec.z*v1_base.x - uvwVec.x*v1_base.z,
                          uvwVec.x*v1_base.y - uvwVec.y*v1_base.x);

// rotate v1 by q, recompute v2
const vec3 v1_rot = v1_base * cos(q) + v2_base * sin(q);

const vec3 v2_rot = vec3(uvwVec.y*v1_rot.z - uvwVec.z*v1_rot.y,
                         uvwVec.z*v1_rot.x - uvwVec.x*v1_rot.z,
                         uvwVec.x*v1_rot.y - uvwVec.y*v1_rot.x);

vec3 colorFunc(float iter, float zx) // zx == |z|^2
{
    // exactly your uK
    float uK = log(log(sqrBailoutRadius));

    // iter - vK * (log(log(zx)) + uK)
    // (у тебя zx = dot(fZ,fZ) где fZ=vec2(z))
    // Здесь zx уже |z|^2 => то же самое.
    // Важно: zx на выходе > 4, так что log(log(zx)) валиден.
    float s = iter - vK * (log(log(zx)) + uK);
    float n = dens * s + disp;

    float e = rmaj * cos(n * float(M_PI) / 360.0);
    float f = rmin * sin(n * float(M_PI) / 360.0);

    vec3 col = abcVec + e * v1_rot + f * v2_rot;
    return col / IterNorm;
}

void main()
{
    dvec2 uv = (dvec2(gl_FragCoord.xy) - 0.5 * iResolution) / iResolution.y;

    double cx = fma(uv.x, iZoom, iCenter.x);
    double cy = fma(uv.y, iZoom, iCenter.y);

    if (insideCardioidOrBulb(cx, cy)) {
        FragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    double zx = 0.0;
    double zy = 0.0;

    int maxIter = iMaxIter;
    int escapedIter = -1;
    double escapedR2 = 0.0;

    // Periodicity checking
    const int CHECK_EVERY = 16;
    const double EPS2 = 1e-28;
    double ax = 0.0, ay = 0.0;
    int sinceAnchor = 0;

    for (int iter = 0; iter < maxIter; ++iter)
    {
        double zx2 = zx * zx;
        double zy2 = zy * zy;

        double two_zx_zy = (zx + zx) * zy;
        double nx = (zx2 - zy2) + cx;
        double ny = two_zx_zy + cy;

        zx = nx;
        zy = ny;

        double r2 = zx * zx + zy * zy;

        if (r2 > 4.0) {
            escapedIter = iter;
            escapedR2 = r2;
            break;
        }

        sinceAnchor++;
        if (sinceAnchor == CHECK_EVERY) {
            double dx = zx - ax;
            double dy = zy - ay;
            if (dx * dx + dy * dy < EPS2) {
                escapedIter = -1; // treat as inside
                break;
            }
            ax = zx; ay = zy;
            sinceAnchor = 0;
        }
    }

    if (escapedIter < 0) {
        FragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    // coloring like your shader: pass iter and |z|^2 as float
    float iterf = float(escapedIter);
    float zx2f  = float(escapedR2);
    FragColor = vec4(colorFunc(iterf, zx2f), 1.0);
}

