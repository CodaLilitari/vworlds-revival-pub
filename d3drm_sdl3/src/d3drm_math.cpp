#include "d3drm_abi.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace {

inline float clamp01(float v) {
    if (!std::isfinite(v) || v <= 0.0f) return 0.0f;
    if (v >= 1.0f) return 1.0f;
    return v;
}

inline uint32_t floatToByte(float v) {
    return static_cast<uint32_t>(clamp01(v) * 255.0f + 0.5f) & 0xFFu;
}

} // namespace

extern "C" {

D3DCOLOR D3DRM_ABI_API D3DRMCreateColorRGB(D3DVALUE red, D3DVALUE green, D3DVALUE blue) {
    return D3DRMCreateColorRGBA(red, green, blue, 1.0f);
}

D3DCOLOR D3DRM_ABI_API D3DRMCreateColorRGBA(D3DVALUE red, D3DVALUE green, D3DVALUE blue, D3DVALUE alpha) {
    const uint32_t a = floatToByte(alpha);
    const uint32_t r = floatToByte(red);
    const uint32_t g = floatToByte(green);
    const uint32_t b = floatToByte(blue);
    return (a << 24) | (r << 16) | (g << 8) | b;
}

D3DVALUE D3DRM_ABI_API D3DRMColorGetRed(D3DCOLOR color) {
    return static_cast<D3DVALUE>((color >> 16) & 0xFFu) / 255.0f;
}

D3DVALUE D3DRM_ABI_API D3DRMColorGetGreen(D3DCOLOR color) {
    return static_cast<D3DVALUE>((color >> 8) & 0xFFu) / 255.0f;
}

D3DVALUE D3DRM_ABI_API D3DRMColorGetBlue(D3DCOLOR color) {
    return static_cast<D3DVALUE>(color & 0xFFu) / 255.0f;
}

D3DVALUE D3DRM_ABI_API D3DRMColorGetAlpha(D3DCOLOR color) {
    return static_cast<D3DVALUE>((color >> 24) & 0xFFu) / 255.0f;
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorAdd(LPD3DVECTOR d, LPD3DVECTOR s1, LPD3DVECTOR s2) {
    if (!d || !s1 || !s2) return nullptr;
    d->x = s1->x + s2->x;
    d->y = s1->y + s2->y;
    d->z = s1->z + s2->z;
    return d;
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorSubtract(LPD3DVECTOR d, LPD3DVECTOR s1, LPD3DVECTOR s2) {
    if (!d || !s1 || !s2) return nullptr;
    d->x = s1->x - s2->x;
    d->y = s1->y - s2->y;
    d->z = s1->z - s2->z;
    return d;
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorScale(LPD3DVECTOR d, LPD3DVECTOR s, D3DVALUE factor) {
    if (!d || !s) return nullptr;
    d->x = s->x * factor;
    d->y = s->y * factor;
    d->z = s->z * factor;
    return d;
}

D3DVALUE D3DRM_ABI_API D3DRMVectorDotProduct(LPD3DVECTOR s1, LPD3DVECTOR s2) {
    if (!s1 || !s2) return 0.0f;
    return s1->x * s2->x + s1->y * s2->y + s1->z * s2->z;
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorCrossProduct(LPD3DVECTOR d, LPD3DVECTOR s1, LPD3DVECTOR s2) {
    if (!d || !s1 || !s2) return nullptr;
    const float x = s1->y * s2->z - s1->z * s2->y;
    const float y = s1->z * s2->x - s1->x * s2->z;
    const float z = s1->x * s2->y - s1->y * s2->x;
    d->x = x;
    d->y = y;
    d->z = z;
    return d;
}

D3DVALUE D3DRM_ABI_API D3DRMVectorModulus(LPD3DVECTOR v) {
    if (!v) return 0.0f;
    return std::sqrt(v->x * v->x + v->y * v->y + v->z * v->z);
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorNormalize(LPD3DVECTOR v) {
    if (!v) return nullptr;
    const float len = D3DRMVectorModulus(v);
    if (!std::isfinite(len) || !(len > 1e-12f)) {
        v->x = 1.0f;
        v->y = 0.0f;
        v->z = 0.0f;
        return nullptr;
    }
    const float inv = 1.0f / len;
    v->x *= inv;
    v->y *= inv;
    v->z *= inv;
    return v;
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorReflect(LPD3DVECTOR d, LPD3DVECTOR ray, LPD3DVECTOR norm) {
    if (!d || !ray || !norm) return nullptr;
    // D3DRM spec: d = 2*(ray.norm)*norm - ray
    const float dot2 = 2.0f * D3DRMVectorDotProduct(ray, norm);
    const float x = dot2 * norm->x - ray->x;
    const float y = dot2 * norm->y - ray->y;
    const float z = dot2 * norm->z - ray->z;
    d->x = x;
    d->y = y;
    d->z = z;
    return d;
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorRotate(LPD3DVECTOR r, LPD3DVECTOR v, LPD3DVECTOR axis, D3DVALUE theta) {
    if (!r || !v || !axis) return nullptr;
    D3DVECTOR a = *axis;
    if (!D3DRMVectorNormalize(&a)) {
        *r = *v;
        return r;
    }
    D3DRMQUATERNION q;
    D3DRMQuaternionFromRotation(&q, &a, theta);
    D3DRMMATRIX4D m;
    D3DRMMatrixFromQuaternion(m, &q);
    const float vx = v->x, vy = v->y, vz = v->z;
    r->x = vx * m[0][0] + vy * m[1][0] + vz * m[2][0];
    r->y = vx * m[0][1] + vy * m[1][1] + vz * m[2][1];
    r->z = vx * m[0][2] + vy * m[1][2] + vz * m[2][2];
    return r;
}

LPD3DVECTOR D3DRM_ABI_API D3DRMVectorRandom(LPD3DVECTOR d) {
    if (!d) return nullptr;
    do {
        d->x = (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)) * 2.0f - 1.0f;
        d->y = (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)) * 2.0f - 1.0f;
        d->z = (static_cast<float>(std::rand()) / static_cast<float>(RAND_MAX)) * 2.0f - 1.0f;
    } while (D3DRMVectorModulus(d) < 1e-4f);
    D3DRMVectorNormalize(d);
    return d;
}

LPD3DRMQUATERNION D3DRM_ABI_API D3DRMQuaternionFromRotation(LPD3DRMQUATERNION quat, LPD3DVECTOR v, D3DVALUE theta) {
    if (!quat || !v) return nullptr;
    D3DVECTOR axis = *v;
    const float len = D3DRMVectorModulus(&axis);
    if (!std::isfinite(len) || !(len > 1e-12f) || !std::isfinite(theta)) {
        quat->s = 1.0f;
        quat->v = { 0.0f, 0.0f, 0.0f };
        return quat;
    }
    const float half = theta * 0.5f;
    const float s = std::sin(half) / len;
    quat->s = std::cos(half);
    quat->v.x = axis.x * s;
    quat->v.y = axis.y * s;
    quat->v.z = axis.z * s;
    return quat;
}

LPD3DRMQUATERNION D3DRM_ABI_API D3DRMQuaternionMultiply(LPD3DRMQUATERNION q, LPD3DRMQUATERNION a, LPD3DRMQUATERNION b) {
    if (!q || !a || !b) return nullptr;
    D3DRMQUATERNION res;
    res.s = a->s * b->s - (a->v.x * b->v.x + a->v.y * b->v.y + a->v.z * b->v.z);
    res.v.x = a->s * b->v.x + b->s * a->v.x + (a->v.y * b->v.z - a->v.z * b->v.y);
    res.v.y = a->s * b->v.y + b->s * a->v.y + (a->v.z * b->v.x - a->v.x * b->v.z);
    res.v.z = a->s * b->v.z + b->s * a->v.z + (a->v.x * b->v.y - a->v.y * b->v.x);
    *q = res;
    return q;
}

LPD3DRMQUATERNION D3DRM_ABI_API D3DRMQuaternionSlerp(LPD3DRMQUATERNION q, LPD3DRMQUATERNION a, LPD3DRMQUATERNION b, D3DVALUE alpha) {
    if (!q || !a || !b) return nullptr;
    float cosTheta = a->s * b->s + a->v.x * b->v.x + a->v.y * b->v.y + a->v.z * b->v.z;
    D3DRMQUATERNION bAdj = *b;
    if (cosTheta < 0.0f) {
        cosTheta = -cosTheta;
        bAdj.s = -bAdj.s;
        bAdj.v.x = -bAdj.v.x;
        bAdj.v.y = -bAdj.v.y;
        bAdj.v.z = -bAdj.v.z;
    }
    float k0, k1;
    if (!std::isfinite(cosTheta) || !std::isfinite(alpha)) {
        *q = { 1.0f, { 0.0f, 0.0f, 0.0f } };
        return q;
    }
    if (cosTheta > 0.9995f) {
        k0 = 1.0f - alpha;
        k1 = alpha;
    } else {
        const float theta = std::acos(std::max(0.0f, std::min(1.0f, cosTheta)));
        const float sinTheta = std::sin(theta);
        if (!(sinTheta > 1e-12f)) {
            k0 = 1.0f - alpha;
            k1 = alpha;
        } else {
            k0 = std::sin((1.0f - alpha) * theta) / sinTheta;
            k1 = std::sin(alpha * theta) / sinTheta;
        }
    }
    q->s = k0 * a->s + k1 * bAdj.s;
    q->v.x = k0 * a->v.x + k1 * bAdj.v.x;
    q->v.y = k0 * a->v.y + k1 * bAdj.v.y;
    q->v.z = k0 * a->v.z + k1 * bAdj.v.z;
    const float norm = std::sqrt(q->s * q->s + q->v.x * q->v.x + q->v.y * q->v.y + q->v.z * q->v.z);
    if (std::isfinite(norm) && norm > 1e-12f) {
        const float inv = 1.0f / norm;
        q->s *= inv;
        q->v.x *= inv;
        q->v.y *= inv;
        q->v.z *= inv;
    } else {
        *q = { 1.0f, { 0.0f, 0.0f, 0.0f } };
    }
    return q;
}

void D3DRM_ABI_API D3DRMMatrixFromQuaternion(D3DRMMATRIX4D dmMat, LPD3DRMQUATERNION lpDqQuat) {
    if (!dmMat || !lpDqQuat) return;
    float s = lpDqQuat->s;
    float x = lpDqQuat->v.x;
    float y = lpDqQuat->v.y;
    float z = lpDqQuat->v.z;
    const float lenSq = s * s + x * x + y * y + z * z;
    if (std::isfinite(lenSq) && lenSq > 1e-12f) {
        const float inv = 1.0f / std::sqrt(lenSq);
        s *= inv; x *= inv; y *= inv; z *= inv;
    } else {
        s = 1.0f; x = y = z = 0.0f;
    }
    // Left-handed row-vector rotation matrix matching Microsoft D3DRM
    dmMat[0][0] = 1.0f - 2.0f * (y * y + z * z);
    dmMat[0][1] = 2.0f * (x * y + s * z);
    dmMat[0][2] = 2.0f * (x * z - s * y);
    dmMat[0][3] = 0.0f;

    dmMat[1][0] = 2.0f * (x * y - s * z);
    dmMat[1][1] = 1.0f - 2.0f * (x * x + z * z);
    dmMat[1][2] = 2.0f * (y * z + s * x);
    dmMat[1][3] = 0.0f;

    dmMat[2][0] = 2.0f * (x * z + s * y);
    dmMat[2][1] = 2.0f * (y * z - s * x);
    dmMat[2][2] = 1.0f - 2.0f * (x * x + y * y);
    dmMat[2][3] = 0.0f;

    dmMat[3][0] = 0.0f;
    dmMat[3][1] = 0.0f;
    dmMat[3][2] = 0.0f;
    dmMat[3][3] = 1.0f;
}

} // extern "C"
