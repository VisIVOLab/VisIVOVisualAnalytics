#include "ParticleGLView.h"

#include "CameraFraming.h"
#include "ScalarColourRange.h"

#include <QJsonArray>
#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLFramebufferObject>
#include <QOpenGLShaderProgram>
#include <QOpenGLPixelTransferOptions>
#include <QOpenGLTexture>
#include <QOpenGLVertexArrayObject>
#include <QPainter>
#include <QVector2D>
#include <QDebug>
#include <QScopeGuard>
#include <QElapsedTimer>
#include <QMetaObject>
#include <QSurfaceFormat>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Qt::Literals::StringLiterals;

namespace {

// Each particle an instanced quad about it, in the view's plane, reaching
// 2.5 kernel widths (backend/app/particle_raytrace.py: _CUTOFF). A kernel
// narrower than a pixel is widened to one with the same light
// (_MIN_RADIUS_PX), as the backend does.
const char *kSplatVertex = R"(#version 410 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in float a_r;
layout(location = 2) in float a_e;
layout(location = 3) in vec3 a_col;
uniform sampler2D u_lut;
uniform mat4 u_view;
uniform mat4 u_proj;
uniform int u_parallel;
uniform float u_pxPerUnit;   // parallel: pixels per unit; perspective: the focal length in pixels
uniform int u_projected;
uniform int u_scalarColour;
uniform int u_hueLog;
uniform float u_hueLo;     // the colour range's low end (its log10 on a log scale)
uniform float u_hueSpan;   // and its width, both worked out in double; 0: flat
uniform vec3 u_nanColour;
uniform float u_slab;    // a map's half thickness about the focal plane; 0: everything
uniform float u_focal;   // the focal plane's depth
out vec2 v_xy;
out vec3 v_emit;
const float CUT = 2.5;
// By its bits: a compiler's fast maths may take isnan() to be always false.
bool nanValue(float x) { return (floatBitsToUint(x) & 0x7fffffffu) > 0x7f800000u; }
void main() {
    vec2 corner = vec2((gl_VertexID & 1) == 0 ? -1.0 : 1.0, (gl_VertexID & 2) == 0 ? -1.0 : 1.0);
    vec4 c = u_view * vec4(a_pos, 1.0);
    float depth = -c.z;
    // Behind the camera, or outside a map's slab, as the backend leaves it out.
    if (depth <= 0.0 || (u_slab > 0.0 && abs(depth - u_focal) > u_slab)) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        v_xy = vec2(9.0);
        v_emit = vec3(0.0);
        return;
    }
    float rpx = a_r * (u_parallel == 1 ? u_pxPerUnit : u_pxPerUnit / depth);
    float grown = max(rpx, 1.0);
    float w = rpx / grown;
    w *= w;
    float reach = CUT * a_r * grown / max(rpx, 1e-30);
    gl_Position = u_proj * (c + vec4(corner * reach, 0.0, 0.0));
    v_xy = corner * CUT;
    vec3 colour = a_col;
    if (u_scalarColour == 1) {
        // As the stills colour it (particle_render.py, _colours): NaN in the
        // table's NaN colour; on a log scale, a value at or below zero in the
        // lowest colour. No absolute floor: cgs densities reach 1e-30 and less.
        float v = a_col.x;
        if (nanValue(v)) {
            colour = u_nanColour;
        } else {
            float t = 0.0;
            if (u_hueSpan > 0.0) {
                if (u_hueLog == 1)
                    t = v > 0.0 ? (log2(v) * 0.30102999566398120 - u_hueLo) / u_hueSpan : 0.0;
                else
                    t = (v - u_hueLo) / u_hueSpan;
            }
            t = clamp(t, 0.0, 1.0);
            colour = texture(u_lut, vec2(t * (255.0 / 256.0) + 0.5 / 256.0, 0.5)).rgb;
        }
    }
    v_emit = u_projected == 1 ? vec3(a_e * w, a_e * w * a_col.x, 0.0)
                              : colour * (a_e * w);
}
)";

const char *kSplatFragment = R"(#version 410 core
in vec2 v_xy;
in vec3 v_emit;
out vec4 o;
void main() {
    float d2 = dot(v_xy, v_xy);
    if (d2 > 6.25)
        discard;
    o = vec4(v_emit * exp(-d2), 0.0);
}
)";

const char *kToneVertex = R"(#version 410 core
out vec2 v_uv;
void main() {
    vec2 p = vec2((gl_VertexID & 1) == 0 ? -1.0 : 1.0, (gl_VertexID & 2) == 0 ? -1.0 : 1.0);
    v_uv = p * 0.5 + 0.5;
    gl_Position = vec4(p, 0.0, 1.0);
}
)";

// The backend's tone_map (a 3-D render) and _projected_image (a map).
const char *kToneFragment = R"(#version 410 core
in vec2 v_uv;
out vec4 o;
uniform sampler2D u_accum;
uniform sampler2D u_lut;
uniform int u_projected;
uniform float u_exposure;
uniform int u_curve;
uniform float u_stretch;
uniform float u_gamma;
uniform float u_sat;
uniform float u_lo;
uniform float u_hi;
uniform int u_hue;
uniform int u_hueLog;
uniform float u_hueLo;
uniform float u_hueHi;
const vec3 LUMA = vec3(0.2126, 0.7152, 0.0722);
vec3 lut(float t) {
    return texture(u_lut, vec2(clamp(t, 0.0, 1.0) * (255.0 / 256.0) + 0.5 / 256.0, 0.5)).rgb;
}
void main() {
    vec4 a = texture(u_accum, v_uv);
    if (u_projected == 1) {
        float d = a.r;
        if (d <= 0.0) { o = vec4(0.0, 0.0, 0.0, 1.0); return; }
        float b = clamp((log(d) / log(10.0) - u_lo) / (u_hi - u_lo), 0.0, 1.0);
        vec3 rgb;
        if (u_hue == 0) {
            rgb = b > 0.0 ? lut(b) : vec3(0.0);
        } else {
            float m = a.g / d;
            // No absolute floor (a mean of cgs densities is below 1e-30): on
            // a log scale a mean at or below zero takes the lowest hue.
            float span = u_hueHi - u_hueLo;
            float f = 0.0;
            if (span > 0.0) {
                if (u_hueLog == 1)
                    f = m > 0.0 ? (log2(m) * 0.30102999566398120 - u_hueLo) / span : 0.0;
                else
                    f = (m - u_hueLo) / span;
            }
            f = clamp(f, 0.0, 1.0);
            rgb = lut(u_hue == 1 ? 0.3 + 0.7 * f : f) * b;
        }
        o = vec4(clamp(rgb, 0.0, 1.0), 1.0);
        return;
    }
    vec3 rgb = a.rgb;
    float lum = dot(rgb, LUMA);
    float x = lum * u_exposure;
    float m;
    if (u_curve == 0) m = asinh(x * u_stretch) / asinh(u_stretch);
    else if (u_curve == 1) m = log(1.0 + x * u_stretch) / log(1.0 + u_stretch);
    else if (u_curve == 2) m = 1.0 - exp(-x);
    else m = x;
    vec3 c = lum > 0.0 ? rgb * (m / lum) : vec3(0.0);
    if (u_sat != 1.0) {
        float g = dot(c, LUMA);
        c = g + (c - g) * u_sat;
    }
    float peak = max(c.r, max(c.g, c.b));
    if (peak > 1.0)
        c /= peak;
    c = clamp(c, 0.0, 1.0);
    if (u_gamma != 1.0)
        c = pow(c, vec3(1.0 / u_gamma));
    o = vec4(c, 1.0);
}
)";

// A grid's rays, as backend/app/volume_raytrace.py marches them (_march):
// the same rays, start offsets, steps and exact integration of each step.
const char *kMarchFragment = R"(#version 410 core
out vec4 o;
uniform sampler3D u_e;
uniform sampler3D u_c;
uniform sampler2D u_lut;
uniform vec3 u_origin;
uniform vec3 u_forward;
uniform vec3 u_right;
uniform vec3 u_up;
uniform float u_scale;
uniform int u_parallel;
uniform vec2 u_size;
uniform float u_axis;
uniform vec3 u_lo;
uniform vec3 u_hi;
uniform vec3 u_n;
uniform float u_step;
uniform float u_kappa;
uniform int u_moments;
uniform int u_grey;
uniform float u_slabLo;
uniform float u_slabHi;
uniform float u_fpDepth;
const float OPAQUE = 1e-4;
vec3 tc(vec3 p) {
    vec3 span = u_hi - u_lo;
    vec3 g = vec3(span.x > 0.0 ? (p.x - u_lo.x) / span.x * (u_n.x - 1.0) : 0.0,
                  span.y > 0.0 ? (p.y - u_lo.y) / span.y * (u_n.y - 1.0) : 0.0,
                  span.z > 0.0 ? (p.z - u_lo.z) / span.z * (u_n.z - 1.0) : 0.0);
    return (g + 0.5) / u_n;
}
void main() {
    float u = gl_FragCoord.x - u_size.x / 2.0;
    float v = gl_FragCoord.y - u_size.y * u_axis;
    vec3 org, dir;
    if (u_parallel == 1) {
        org = u_origin + (u * u_right + v * u_up) / u_scale;
        dir = u_forward;
    } else {
        org = u_origin;
        dir = normalize(u_forward + (u * u_right + v * u_up) / u_scale);
    }
    // The box: slab by slab, as the backend's _span.
    float t0 = -1e30, t1 = 1e30;
    for (int a = 0; a < 3; ++a) {
        if (abs(dir[a]) < 1e-30) {
            if (org[a] < u_lo[a] || org[a] > u_hi[a]) { o = vec4(0.0); return; }
            continue;
        }
        float ta = (u_lo[a] - org[a]) / dir[a], tb = (u_hi[a] - org[a]) / dir[a];
        t0 = max(t0, min(ta, tb));
        t1 = min(t1, max(ta, tb));
    }
    t0 = max(t0, 0.0);
    float cosf = dot(dir, u_forward);
    if (u_slabHi > u_slabLo && cosf > 1e-12) {
        t0 = max(t0, (u_fpDepth + u_slabLo) / cosf);
        t1 = min(t1, (u_fpDepth + u_slabHi) / cosf);
    }
    if (!(t1 > t0)) { o = vec4(0.0); return; }
    int px = int(gl_FragCoord.x);
    int py = int(u_size.y) - 1 - int(gl_FragCoord.y);   // rows from the top, as the backend's
    float jitter = u_moments == 1 ? 0.5 : float(((px * 73856093) ^ (py * 19349663)) & 1023) / 1024.0;
    vec3 light = vec3(0.0);
    float trans = 1.0;
    float seg = t0;
    for (int k = 0; k < 8192 && seg < t1; ++k) {
        float dl = min(u_step, t1 - seg);
        float t = seg + jitter * dl;
        seg += u_step;
        vec3 q = tc(org + t * dir);
        float e = texture(u_e, q).r;
        if (e <= 0.0)
            continue;
        if (u_grey == 1) {
            light.r += e * dl;
            continue;
        }
        float c = texture(u_c, q).r;
        if (u_moments == 1) {
            light.r += e * dl;
            light.g += e * c * dl;
            continue;
        }
        float kk = u_kappa * e;
        float f;
        if (kk > 0.0) {
            float lost = 1.0 - exp(-kk * dl);
            f = trans * e * lost / kk;
            trans *= 1.0 - lost;
        } else {
            f = trans * e * dl;
        }
        float i = floor(clamp(c, 0.0, 1.0) * 255.0 + 0.5);
        light += f * texture(u_lut, vec2((i + 0.5) / 256.0, 0.5)).rgb;
        if (trans < OPAQUE)
            break;
    }
    o = vec4(light, 0.0);
}
)";

QVector3D vec(const QJsonObject &o, const QString &key)
{
    const QJsonArray a = o.value(key).toArray();
    return { float(a.at(0).toDouble()), float(a.at(1).toDouble()), float(a.at(2).toDouble()) };
}

double percentile(std::vector<float> &v, double q)
{
    if (v.empty())
        return 0.0;
    const size_t k = std::min(v.size() - 1, size_t(q / 100.0 * double(v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + std::ptrdiff_t(k), v.end());
    return v[k];
}

} // namespace

ParticleGLView::ParticleGLView(QWidget *parent) : QOpenGLWidget(parent)
{
    QSurfaceFormat fmt = format();
    fmt.setVersion(4, 1);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setSamples(0);
    setFormat(fmt);
}

ParticleGLView::~ParticleGLView()
{
    makeCurrent();
    m_splat.reset();
    m_tonePass.reset();
    m_vao.reset();
    m_quadVao.reset();
    m_vbo.reset();
    m_accum.reset();
    m_lutTexture.reset();
    m_march.reset();
    m_emissionTexture.reset();
    m_indexTexture.reset();
    m_quarter.reset();
    doneCurrent();
}

void ParticleGLView::setParticles(const QByteArray &rows, int count, Mode mode,
                                  const visivo::ParticleFrame &frame)
{
    m_rows = rows;
    m_count = count;
    m_mode = mode;
    m_frame = frame;
    // The box the particles fill (the first three fields of every row), in
    // the table's coordinates: the overlay labels it and draws it with the
    // camera, which is in them too.
    const int fields = mode == Mode::Light ? 8 : 6;
    const float *f = reinterpret_cast<const float *>(rows.constData());
    m_hasBounds = count > 0;
    m_bounds = { 1e300, -1e300, 1e300, -1e300, 1e300, -1e300 };
    for (int i = 0; i < count; ++i, f += fields)
        for (int a = 0; a < 3; ++a) {
            if (!std::isfinite(f[a]))
                continue;
            const double v = frame.origin[size_t(a)] + frame.scale * double(f[a]);
            m_bounds[2 * a] = std::min(m_bounds[2 * a], v);
            m_bounds[2 * a + 1] = std::max(m_bounds[2 * a + 1], v);
        }
    m_upload = true;
    m_stats = false;
    m_framePending = true;
    update();
}

void ParticleGLView::setGrid(Grid grid, Mode mode)
{
    m_grid = std::move(grid);
    m_mode = mode;
    m_count = 0;
    m_rows.clear();
    m_frame = {};   // a grid's box is in the table's coordinates
    m_hasGrid = m_grid.nx > 0 && m_grid.ny > 0 && m_grid.nz > 0;
    m_hasBounds = m_hasGrid;
    m_bounds = m_grid.box;
    m_gridUpload = m_hasGrid;
    m_kappaStale = true;
    m_stats = false;
    m_framePending = true;
    update();
}

void ParticleGLView::setCamera(const QJsonObject &camera)
{
    m_camera = camera;
    update();
}

void ParticleGLView::setTone(const Tone &tone)
{
    const bool lutChanged = tone.lut != m_tone.lut;
    const bool scalarColourChanged = lutChanged || tone.hueLog != m_tone.hueLog
            || tone.hueMin != m_tone.hueMin || tone.hueMax != m_tone.hueMax;
    const bool hueChanged = tone.hue != m_tone.hue || tone.hueLog != m_tone.hueLog
            || tone.slab != m_tone.slab || tone.absorption != m_tone.absorption
            || tone.quality != m_tone.quality;
    if (tone.absorption != m_tone.absorption || tone.quality != m_tone.quality)
        m_kappaStale = true;
    // What the bar shows (its colours, range, title, note, and the kernel the note names).
    if (lutChanged || scalarColourChanged || hueChanged || tone.barNote != m_tone.barNote
        || tone.barTitle != m_tone.barTitle || tone.kernel != m_tone.kernel
        || tone.ev != m_tone.ev || tone.decades != m_tone.decades
        || tone.hueConstant != m_tone.hueConstant)
        m_overlayPending = true;
    m_tone = tone;
    m_lutDirty = m_lutDirty || lutChanged;
    if (hueChanged || (m_mode == Mode::LightScalar && scalarColourChanged))
        m_stats = false;
    update();
}

void ParticleGLView::setOverlayShown(bool box, bool colourbar)
{
    m_showBox = box;
    m_showBar = colourbar;
    update();
}

void ParticleGLView::densityWindow(double &lo, double &hi) const
{
    const double stop = m_tone.ev * std::log10(2.0);
    hi = m_logHi - stop;
    lo = m_tone.decades > 0 ? hi - m_tone.decades : m_logLo - stop;
    if (!(hi > lo))
        lo = hi - 1.0;   // a flat map, as the backend's density_brightness
}

visivo::RaytraceOverlay ParticleGLView::overlay() const
{
    visivo::RaytraceOverlay o;
    o.box = m_showBox;
    o.colourbar = m_showBar;
    o.barOutside = true;   // in the strip beside the view (#682)
    o.hasBounds = m_hasBounds;
    o.bounds = m_bounds;
    o.parallel = m_mode == Mode::Projected;
    o.title = m_tone.barTitle;
    o.note = m_tone.barNote;
    o.font = VolumeColorbar::barFont();   // the one bar font, on screen and in a file
    if (m_mode == Mode::Projected) {
        if (!m_stats)
            return o;
        if (m_tone.hue == Hue::Density) {
            double lo, hi;
            densityWindow(lo, hi);
            o.lut = m_tone.lut;
            o.lo = std::pow(10.0, lo);
            o.hi = std::pow(10.0, hi);
            o.log = true;
            if (o.title.isEmpty())
                o.title = u"Column (relative)"_s;
        } else if (m_tone.hue == Hue::NamedMap) {
            // The part of the map the hue takes (from 30 % up).
            const size_t n = m_tone.lut.size();
            o.lut.assign(m_tone.lut.begin() + std::ptrdiff_t(0.3 * double(n)), m_tone.lut.end());
            o.lo = m_tone.hueLog ? std::pow(10.0, m_hueLo) : m_hueLo;
            o.hi = m_tone.hueLog ? std::pow(10.0, m_hueHi) : m_hueHi;
            o.log = m_tone.hueLog;
        } else {   // the view's colours, or a grid's table over its quantity
            o.lut = m_tone.lut;
            o.lo = m_tone.hueMin;
            o.hi = m_tone.hueMax;
            // Linear when a log range reaches zero, as the picture is drawn.
            o.log = m_tone.hue == Hue::Index
                    ? m_tone.hueLog
                    : visivo::scalarColourRange(m_tone.hueMin, m_tone.hueMax, m_tone.hueLog).log;
            o.constant = m_tone.hueConstant;
        }
        o.hasBar = !o.lut.empty() && o.hi > o.lo;
        return o;
    }
    // A 3-D render: the view's colours, when it has a colour column.
    o.lut = m_tone.lut;
    o.lo = m_tone.hueMin;
    o.hi = m_tone.hueMax;
    // Linear when a log range reaches zero, as the splats are coloured.
    o.log = visivo::scalarColourRange(m_tone.hueMin, m_tone.hueMax, m_tone.hueLog).log;
    o.constant = m_tone.hueConstant;
    o.hasBar = !o.lut.empty() && o.hi > o.lo;
    return o;
}

void ParticleGLView::setImageAspect(double aspect)
{
    if (aspect > 0 && aspect != m_aspect) {
        m_aspect = aspect;
        m_stats = false;
        // The statistics (and a bar made from them) are of the new size once drawn: the strip
        // beside the view is told then (#734).
        m_overlayPending = true;
        update();
    }
}

void ParticleGLView::setBottomInset(int logicalPx)
{
    m_bottomInset = std::max(0, logicalPx);
    update();
}

double ParticleGLView::axisFromBottom() const
{
    return visivo::framing::axisFromBottom(
            visivo::framing::shapeOf(width(), height(), m_bottomInset));
}

QRect ParticleGLView::imageRect() const
{
    const double dpr = devicePixelRatioF();
    const int W = int(width() * dpr), H = int(height() * dpr);
    int w = W, h = int(W / m_aspect);
    if (h > H) {
        h = H;
        w = int(H * m_aspect);
    }
    return { (W - w) / 2, (H - h) / 2, std::max(1, w), std::max(1, h) };
}

void ParticleGLView::initializeGL()
{
    initializeOpenGLFunctions();
    m_splat = std::make_unique<QOpenGLShaderProgram>();
    m_tonePass = std::make_unique<QOpenGLShaderProgram>();
    if (!m_splat->addShaderFromSourceCode(QOpenGLShader::Vertex, kSplatVertex)
        || !m_splat->addShaderFromSourceCode(QOpenGLShader::Fragment, kSplatFragment)
        || !m_splat->link()
        || !m_tonePass->addShaderFromSourceCode(QOpenGLShader::Vertex, kToneVertex)
        || !m_tonePass->addShaderFromSourceCode(QOpenGLShader::Fragment, kToneFragment)
        || !m_tonePass->link()) {
        const QString reason = u"The GPU preview's shaders did not build: "_s + m_splat->log()
                + m_tonePass->log();
        emitAfterPaint([this, reason]() { emit failed(reason); });   // its caller swaps pages
        return;
    }
    m_march = std::make_unique<QOpenGLShaderProgram>();
    if (!m_march->addShaderFromSourceCode(QOpenGLShader::Vertex, kToneVertex)
        || !m_march->addShaderFromSourceCode(QOpenGLShader::Fragment, kMarchFragment)
        || !m_march->link()) {
        const QString reason = u"The GPU preview's ray-march did not build: "_s + m_march->log();
        emitAfterPaint([this, reason]() { emit failed(reason); });
        return;
    }
    m_vao = std::make_unique<QOpenGLVertexArrayObject>();
    m_vao->create();
    m_quadVao = std::make_unique<QOpenGLVertexArrayObject>();
    m_quadVao->create();
    m_vbo = std::make_unique<QOpenGLBuffer>(QOpenGLBuffer::VertexBuffer);
    m_vbo->create();
    m_ready = true;
}

void ParticleGLView::resizeGL(int, int)
{
    m_stats = false;   // another size: other statistics
    m_overlayPending = true;   // and a bar made from them, told once drawn (#734)
}

void ParticleGLView::ensureTarget(const QSize &size)
{
    if (m_accum && m_accum->size() == size)
        return;
    QOpenGLFramebufferObjectFormat fmt;
    fmt.setAttachment(QOpenGLFramebufferObject::NoAttachment);
    fmt.setInternalTextureFormat(GL_RGBA32F);
    m_accum = std::make_unique<QOpenGLFramebufferObject>(size, fmt);
    m_stats = false;
}

void ParticleGLView::accumulate(const QSize &size)
{
    if (m_hasGrid) {
        const double kappa = m_tone.absorption > 0 && m_mode == Mode::Light ? gridKappa(size)
                                                                              : 0.0;
        m_accum->bind();
        march(size, kappa, false);
        m_accum->release();
        return;
    }
    if (m_upload) {
        const int fields = m_mode == Mode::Light ? 8 : 6;
        m_vao->bind();
        m_vbo->bind();
        m_vbo->allocate(m_rows.constData(), int(m_rows.size()));
        const int stride = fields * int(sizeof(float));
        for (int loc = 0; loc < 4; ++loc)
            glEnableVertexAttribArray(GLuint(loc));
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(0));
        glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(12));
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(16));
        glVertexAttribPointer(3, m_mode == Mode::Light ? 3 : 1, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<void *>(20));
        for (int loc = 0; loc < 4; ++loc)
            glVertexAttribDivisor(GLuint(loc), 1);
        m_vbo->release();
        m_vao->release();
        m_rows.clear();   // on the GPU now
        m_upload = false;
    }

    // The camera, as the backend projects (particle_raytrace.project): a
    // projected map always without perspective (parallel_camera). Moved into
    // the particles' frame in double first (the backend's _local_camera): a
    // float camera 1e9 from 0 would not tell 1e9 from 1e9 + 1, nor see how
    // far it is from its focal point.
    const QJsonObject cam = m_frame.localCamera(m_camera);
    const QVector3D pos = vec(cam, u"position"_s), fp = vec(cam, u"focal_point"_s);
    const QVector3D up = vec(cam, u"view_up"_s);
    const double angle = cam.value(u"view_angle"_s).toDouble(30.0);
    const double dist = std::max(1e-30, double((fp - pos).length()));
    const bool parallel = m_mode == Mode::Projected || cam.value(u"parallel"_s).toBool();
    const double half = cam.value(u"parallel"_s).toBool()
            ? cam.value(u"parallel_scale"_s).toDouble(1.0)
            : dist * std::tan(angle * M_PI / 360.0);
    QMatrix4x4 view;
    view.lookAt(pos, fp, up);
    QMatrix4x4 proj;
    const double aspect = double(size.width()) / size.height();
    const double far = 1e6 * dist;
    if (parallel)
        proj.ortho(float(-half * aspect), float(half * aspect), float(-half), float(half), 0.0f,
                   float(far));
    else
        proj.perspective(float(angle), float(aspect), float(1e-4 * dist), float(far));
    if (m_bottomInset > 0) {   // the picture up by half the covered strip, as VTK's window centre
        QMatrix4x4 lift;
        lift.translate(0.0f, float(2.0 * axisFromBottom() - 1.0));
        proj = lift * proj;
    }
    const double pxPerUnit = parallel ? (size.height() / 2.0) / half
                                      : (size.height() / 2.0) / std::tan(angle * M_PI / 360.0);

    m_accum->bind();
    glViewport(0, 0, size.width(), size.height());
    // The overlay's QPainter may leave these on.
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_TEST);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);   // emission adds up, in any order
    m_splat->bind();
    m_splat->setUniformValue("u_view", view);
    m_splat->setUniformValue("u_proj", proj);
    m_splat->setUniformValue("u_parallel", parallel ? 1 : 0);
    m_splat->setUniformValue("u_pxPerUnit", float(pxPerUnit));
    m_splat->setUniformValue("u_projected", m_mode == Mode::Projected ? 1 : 0);
    m_splat->setUniformValue("u_scalarColour", m_mode == Mode::LightScalar ? 1 : 0);
    const visivo::ScalarColourRange hue =
            visivo::scalarColourRange(m_tone.hueMin, m_tone.hueMax, m_tone.hueLog);
    m_splat->setUniformValue("u_hueLog", hue.log ? 1 : 0);
    m_splat->setUniformValue("u_hueLo", float(hue.lo));
    m_splat->setUniformValue("u_hueSpan", float(hue.span));
    m_splat->setUniformValue("u_nanColour", m_tone.nanColour);
    glActiveTexture(GL_TEXTURE0);
    m_lutTexture->bind(0);
    m_splat->setUniformValue("u_lut", 0);
    // The slab is in the table's units, the particles in the frame's.
    m_splat->setUniformValue("u_slab", float(m_mode == Mode::Projected
                                                     ? m_tone.slab / (2.0 * m_frame.scale)
                                                     : 0.0));
    m_splat->setUniformValue("u_focal", float(dist));
    m_vao->bind();
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, m_count);
    m_vao->release();
    m_lutTexture->release(0);
    m_splat->release();
    glDisable(GL_BLEND);
    m_accum->release();
}

void ParticleGLView::settle()
{
    m_stats = false;
    update();
}

void ParticleGLView::toneTo(GLuint fbo, const QSize &size)
{
    if (!m_stats) {
        // The statistics the backend grades by, from this buffer.
        std::vector<float> rgba(size_t(size.width()) * size.height() * 4);
        m_accum->bind();
        glReadPixels(0, 0, size.width(), size.height(), GL_RGBA, GL_FLOAT, rgba.data());
        m_accum->release();
        std::vector<float> a, b;
        a.reserve(rgba.size() / 4);
        if (m_mode != Mode::Projected) {
            for (size_t i = 0; i < rgba.size(); i += 4) {
                const float lum = 0.2126f * rgba[i] + 0.7152f * rgba[i + 1] + 0.0722f * rgba[i + 2];
                if (lum > 0)
                    a.push_back(lum);
            }
            const double ref = percentile(a, 99.5);
            m_autoExposure = ref > 0 ? 1.0 / ref : 1.0;
        } else {
            for (size_t i = 0; i < rgba.size(); i += 4) {
                if (rgba[i] <= 0)
                    continue;
                a.push_back(std::log10(rgba[i]));
                const float mean = rgba[i + 1] / rgba[i];
                if (!m_tone.hueLog)
                    b.push_back(mean);
                else if (mean > 0)
                    b.push_back(std::log10(mean));
            }
            m_logLo = percentile(a, 1.0);
            m_logHi = percentile(a, 99.9);
            m_hueLo = percentile(b, 1.0);
            m_hueHi = percentile(b, 99.0);
        }
        m_stats = true;
    }
    ensureLut();
    double lo, hi;
    densityWindow(lo, hi);
    const int curve = m_tone.curve == u"log"_s ? 1 : m_tone.curve == u"exponential"_s ? 2
                    : m_tone.curve == u"linear"_s ? 3 : 0;
    double hueLo = m_hueLo, hueHi = m_hueHi;
    bool hueLog = m_tone.hueLog;
    if (m_tone.hue == Hue::ViewColours) {
        // The view's own range, as the 3-D render's splats take it: linear
        // when a log range reaches zero.
        const visivo::ScalarColourRange r =
                visivo::scalarColourRange(m_tone.hueMin, m_tone.hueMax, m_tone.hueLog);
        hueLo = r.lo;
        hueHi = r.lo + r.span;
        hueLog = r.log;
    } else if (m_tone.hue == Hue::Index) {   // the mean index is the table's place
        hueLo = 0.0;
        hueHi = 1.0;
        hueLog = false;
    }
    toneWith(fbo, lo, hi, curve, hueLo, hueHi, hueLog);
}

void ParticleGLView::ensureLut()
{
    if (m_lutDirty) {
        std::vector<float> rgb;
        for (const QVector3D &c : m_tone.lut)
            rgb.insert(rgb.end(), { c.x(), c.y(), c.z() });
        if (rgb.empty())
            rgb = { 0, 0, 0, 1, 1, 1 };
        m_lutTexture = std::make_unique<QOpenGLTexture>(QOpenGLTexture::Target2D);
        m_lutTexture->setSize(int(rgb.size() / 3), 1);
        m_lutTexture->setFormat(QOpenGLTexture::RGB32F);
        m_lutTexture->allocateStorage(QOpenGLTexture::RGB, QOpenGLTexture::Float32);
        m_lutTexture->setData(QOpenGLTexture::RGB, QOpenGLTexture::Float32, rgb.data());
        m_lutTexture->setMinMagFilters(QOpenGLTexture::Linear, QOpenGLTexture::Linear);
        m_lutTexture->setWrapMode(QOpenGLTexture::ClampToEdge);
        m_lutDirty = false;
    }
}

void ParticleGLView::toneWith(GLuint fbo, double lo, double hi, int curve, double hueLo,
                              double hueHi, bool hueLog)
{
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    m_tonePass->bind();
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_accum->texture());
    glActiveTexture(GL_TEXTURE1);
    m_lutTexture->bind(1);
    m_tonePass->setUniformValue("u_accum", 0);
    m_tonePass->setUniformValue("u_lut", 1);
    m_tonePass->setUniformValue("u_projected", m_mode == Mode::Projected ? 1 : 0);
    m_tonePass->setUniformValue("u_exposure", float(m_autoExposure * std::pow(2.0, m_tone.ev)));
    m_tonePass->setUniformValue("u_curve", curve);
    m_tonePass->setUniformValue("u_stretch", float(m_tone.stretch));
    m_tonePass->setUniformValue("u_gamma", float(m_tone.gamma));
    m_tonePass->setUniformValue("u_sat", float(m_tone.saturation));
    m_tonePass->setUniformValue("u_lo", float(lo));
    m_tonePass->setUniformValue("u_hi", float(hi));
    m_tonePass->setUniformValue("u_hue", m_tone.hue == Hue::Density ? 0
                                       : m_tone.hue == Hue::NamedMap ? 1 : 2);
    m_tonePass->setUniformValue("u_hueLog", hueLog ? 1 : 0);
    m_tonePass->setUniformValue("u_hueLo", float(hueLo));
    m_tonePass->setUniformValue("u_hueHi", float(hueHi));
    m_quadVao->bind();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    m_quadVao->release();
    m_lutTexture->release(1);
    glActiveTexture(GL_TEXTURE0);
    m_tonePass->release();
}

void ParticleGLView::march(const QSize &size, double kappa, bool grey)
{
    if (m_gridUpload) {
        const auto upload = [this](std::unique_ptr<QOpenGLTexture> &tex,
                                   QOpenGLTexture::TextureFormat format,
                                   QOpenGLTexture::PixelType type, const QByteArray &data) {
            tex = std::make_unique<QOpenGLTexture>(QOpenGLTexture::Target3D);
            tex->setSize(m_grid.nx, m_grid.ny, m_grid.nz);
            tex->setFormat(format);
            tex->allocateStorage(QOpenGLTexture::Red, type);
            QOpenGLPixelTransferOptions rows;
            rows.setAlignment(1);   // float16 rows of an odd width
            tex->setData(QOpenGLTexture::Red, type, data.constData(), &rows);
            // Trilinear, as the backend samples; clamped at the box's faces.
            tex->setMinMagFilters(QOpenGLTexture::Linear, QOpenGLTexture::Linear);
            tex->setWrapMode(QOpenGLTexture::ClampToEdge);
        };
        upload(m_emissionTexture, QOpenGLTexture::R32F, QOpenGLTexture::Float32,
               m_grid.emission);
        upload(m_indexTexture, QOpenGLTexture::R16F, QOpenGLTexture::Float16, m_grid.index);
        m_grid.emission.clear();   // on the GPU now
        m_grid.index.clear();
        m_gridUpload = false;
    }
    // The camera, as the backend's (_rays); a map without perspective
    // (parallel_camera).
    const QVector3D pos = vec(m_camera, u"position"_s), fp = vec(m_camera, u"focal_point"_s);
    QVector3D forward = (fp - pos).normalized();
    QVector3D right = QVector3D::crossProduct(forward, vec(m_camera, u"view_up"_s)).normalized();
    const QVector3D up = QVector3D::crossProduct(right, forward);
    const double angle = m_camera.value(u"view_angle"_s).toDouble(30.0);
    const double dist = double((fp - pos).length());
    bool parallel = m_camera.value(u"parallel"_s).toBool();
    double half = m_camera.value(u"parallel_scale"_s).toDouble(1.0);
    if (m_mode == Mode::Projected && !parallel) {
        parallel = true;
        half = dist * std::tan(angle * M_PI / 360.0);
    }
    const double scale = parallel ? size.height() / (2.0 * std::max(half, 1e-30))
                                  : (size.height() / 2.0) / std::tan(angle * M_PI / 360.0);
    const auto &b = m_grid.box;
    const QVector3D n(float(m_grid.nx), float(m_grid.ny), float(m_grid.nz));
    // Samples per voxel of this grid (backend: default_step × 2 / quality).
    std::array<double, 3> side{ (b[1] - b[0]) / std::max(1, m_grid.nx - 1),
                                (b[3] - b[2]) / std::max(1, m_grid.ny - 1),
                                (b[5] - b[4]) / std::max(1, m_grid.nz - 1) };
    double voxel = 1e300;
    for (double sd : side)
        if (sd > 0)
            voxel = std::min(voxel, sd);
    if (!(voxel < 1e300))
        voxel = 1.0;
    // At most 8000 steps across the box: the shader's loop ends at 8192.
    const double diag = std::sqrt((b[1] - b[0]) * (b[1] - b[0]) + (b[3] - b[2]) * (b[3] - b[2])
                                  + (b[5] - b[4]) * (b[5] - b[4]));
    const double step = std::max(voxel / std::max(0.25, m_tone.quality), diag / 8000.0);
    const bool moments = m_mode == Mode::Projected && !grey;
    const double slab = m_mode == Mode::Projected ? m_tone.slab : 0.0;

    glViewport(0, 0, size.width(), size.height());
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    m_march->bind();
    m_emissionTexture->bind(0);
    m_indexTexture->bind(1);
    m_lutTexture->bind(2);
    m_march->setUniformValue("u_e", 0);
    m_march->setUniformValue("u_c", 1);
    m_march->setUniformValue("u_lut", 2);
    m_march->setUniformValue("u_origin", pos);
    m_march->setUniformValue("u_forward", forward);
    m_march->setUniformValue("u_right", right);
    m_march->setUniformValue("u_up", up);
    m_march->setUniformValue("u_scale", float(scale));
    m_march->setUniformValue("u_parallel", parallel ? 1 : 0);
    m_march->setUniformValue("u_size", QVector2D(float(size.width()), float(size.height())));
    m_march->setUniformValue("u_axis", float(axisFromBottom()));
    m_march->setUniformValue("u_lo", QVector3D(float(b[0]), float(b[2]), float(b[4])));
    m_march->setUniformValue("u_hi", QVector3D(float(b[1]), float(b[3]), float(b[5])));
    m_march->setUniformValue("u_n", n);
    m_march->setUniformValue("u_step", float(step));
    m_march->setUniformValue("u_kappa", float(kappa));
    m_march->setUniformValue("u_moments", moments ? 1 : 0);
    m_march->setUniformValue("u_grey", grey ? 1 : 0);
    m_march->setUniformValue("u_slabLo", float(slab > 0 ? -slab / 2.0 : 0.0));
    m_march->setUniformValue("u_slabHi", float(slab > 0 ? slab / 2.0 : 0.0));
    m_march->setUniformValue("u_fpDepth", float(dist));
    m_quadVao->bind();
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    m_quadVao->release();
    m_lutTexture->release(2);
    m_indexTexture->release(1);
    m_emissionTexture->release(0);
    glActiveTexture(GL_TEXTURE0);
    m_march->release();
}

double ParticleGLView::gridKappa(const QSize &size)
{
    // Kept while the view turns; measured again when it settles (or the
    // absorption changes), as the exposure is.
    if (!m_kappaStale && m_stats)
        return m_kappa;
    const QSize quarter(std::max(16, size.width() / 4), std::max(16, size.height() / 4));
    if (!m_quarter || m_quarter->size() != quarter) {
        QOpenGLFramebufferObjectFormat fmt;
        fmt.setAttachment(QOpenGLFramebufferObject::NoAttachment);
        fmt.setInternalTextureFormat(GL_RGBA32F);
        m_quarter = std::make_unique<QOpenGLFramebufferObject>(quarter, fmt);
    }
    m_quarter->bind();
    march(quarter, 0.0, true);
    std::vector<float> rgba(size_t(quarter.width()) * quarter.height() * 4);
    glReadPixels(0, 0, quarter.width(), quarter.height(), GL_RGBA, GL_FLOAT, rgba.data());
    m_quarter->release();
    std::vector<float> lit;
    for (size_t i = 0; i < rgba.size(); i += 4)
        if (rgba[i] > 0)
            lit.push_back(rgba[i]);
    const double ref = percentile(lit, 99.5);
    m_kappa = ref > 0 ? m_tone.absorption / ref : 0.0;
    m_kappaStale = false;
    return m_kappa;
}

void ParticleGLView::paintGL()
{
    // Frames per second while it is being turned, for the diagnostics log.
    static QElapsedTimer clock;
    static int frames = 0;
    static double busyMs = 0.0;
    QElapsedTimer busy;
    busy.start();
    const auto count = qScopeGuard([&]() {
        busyMs += busy.nsecsElapsed() / 1.0e6;
        if (!clock.isValid())
            clock.start();
        if (++frames, clock.elapsed() >= 1000) {
            qDebug().noquote() << u"[gpu-preview] %1 frames in %2 ms, %3 ms each to submit"_s
                                          .arg(frames).arg(clock.elapsed())
                                          .arg(busyMs / frames, 0, 'f', 1);
            frames = 0;
            busyMs = 0.0;
            clock.restart();
        }
    });
    const GLuint screen = defaultFramebufferObject();
    glBindFramebuffer(GL_FRAMEBUFFER, screen);
    glDisable(GL_SCISSOR_TEST);   // the last frame's overlay painter may have left it on
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    if (!m_ready || !hasParticles() || m_camera.isEmpty())
        return;
    const QRect rect = imageRect();
    ensureTarget(rect.size());
    ensureLut();   // a grid's light takes its colours from the table
    accumulate(rect.size());
    glBindFramebuffer(GL_FRAMEBUFFER, screen);
    glViewport(rect.x(), rect.y(), rect.width(), rect.height());
    toneTo(screen, rect.size());
    // The box and colour bar, in the widget's own coordinates.
    const double dpr = devicePixelRatioF();
    QPainter painter(this);
    // The box where this view casts it; a still or a frame is rendered centred, so overlay()
    // itself does not say so.
    visivo::RaytraceOverlay shown = overlay();
    shown.axisFromBottom = axisFromBottom();
    shown.axes = m_axesMarker;
    visivo::paintRaytraceOverlay(painter,
                                 QRectF(rect.x() / dpr, rect.y() / dpr, rect.width() / dpr,
                                        rect.height() / dpr),
                                 m_camera, shown);
    painter.end();
    const bool frame = std::exchange(m_framePending, false);
    const bool overlayDue = std::exchange(m_overlayPending, false);
    if (frame || overlayDue)
        emitAfterPaint([this, frame, overlayDue]() {
            if (frame)
                emit frameReady();
            if (overlayDue)
                emit overlayChanged();
        });
}

void ParticleGLView::emitAfterPaint(std::function<void()> emitter)
{
    // The listeners show, hide and resize the widgets around this one (the colour-bar strip
    // beside it, the loading cover over it). Run inside paintGL, a resize recreates this
    // widget's texture while the window's compositor already holds the old one for the flush
    // that follows, and that flush reads a freed texture (#733). So they hear of it once this
    // paint, and the flush, are over; the posted call is dropped if the view is gone by then.
    QMetaObject::invokeMethod(this, std::move(emitter), Qt::QueuedConnection);
}
