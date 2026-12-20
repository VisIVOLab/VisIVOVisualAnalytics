// test_publication_figure.cpp
// See TestPublicationFigure.h.

#include "TestPublicationFigure.h"

#include "app/BackendClient.h"
#include "PublicationFigureSpec.h"
#include "vtk/LutScale.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace vf = visivo::figure;

namespace {

/// A backend that answers POST /v1/products/publication_figure and
/// /v1/products/figure_colour_maps with @p body and keeps what it was sent.
class FigureServer : public QObject
{
public:
    explicit FigureServer(QByteArray body) : body(std::move(body))
    {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *s = server.nextPendingConnection()) {
                auto *buffer = new QByteArray;
                QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
                QObject::connect(s, &QObject::destroyed, s, [buffer]() { delete buffer; });
                QObject::connect(s, &QTcpSocket::readyRead, this, [this, s, buffer]() {
                    *buffer += s->readAll();
                    const qsizetype end = buffer->indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const QByteArray head = buffer->left(end).toLower();
                    qsizetype length = 0;
                    const qsizetype at = head.indexOf("content-length:");
                    if (at >= 0)
                        length = head.mid(at + 15, head.indexOf("\r\n", at) - at - 15)
                                         .trimmed()
                                         .toLongLong();
                    if (buffer->size() < end + 4 + length)
                        return;
                    const QByteArray line = buffer->left(buffer->indexOf("\r\n"));
                    const bool route = line.startsWith("POST /v1/products/publication_figure ")
                            || line.startsWith("POST /v1/products/figure_colour_maps ");
                    if (route) {
                        requestBody = buffer->mid(end + 4, length);
                        requestLine = line;
                    }
                    buffer->clear();
                    const QByteArray payload =
                            route ? this->body : QByteArray(R"({"detail":"Not Found"})");
                    s->write(QByteArray("HTTP/1.1 ") + (route ? "200" : "404") + " X\r\n"
                             "Content-Type: application/json\r\nContent-Length: "
                             + QByteArray::number(payload.size())
                             + "\r\nConnection: close\r\n\r\n" + payload);
                    s->disconnectFromHost();
                });
            }
        });
    }
    QString url() const { return u"http://127.0.0.1:%1"_s.arg(server.serverPort()); }

    QTcpServer server;
    QByteArray body;
    QByteArray requestBody;
    QByteArray requestLine;
};

QJsonObject body(const vf::Options &o, const vf::Overlays &ov = {}, bool preview = false)
{
    return vf::requestBody(u"ds1"_s, o, ov, preview, u"field_figure"_s);
}

visivo::contours::LineSource square(double level, const QString &colour, bool negativeDash)
{
    // One closed line of four segments: 0-1-2-3-0, in source pixels.
    visivo::contours::LineSource s;
    s.points = { { 10, 10 }, { 20, 10 }, { 20, 20 }, { 10, 20 } };
    s.level = { level, level, level, level };
    s.segments = { 0, 1, 1, 2, 2, 3, 3, 0 };
    s.levels = { level };
    s.colours = { colour };
    s.dashNegative = negativeDash;
    s.lineWidth = 2.5;
    return s;
}

}   // namespace

void TestPublicationFigure::defaultsAreTheOneClickFigure()
{
    const QJsonObject b = body({});
    QCOMPARE(b.value(u"dataset_id"_s).toString(), u"ds1"_s);
    QCOMPARE(b.value(u"cmap"_s).toString(), u"Inferno"_s);
    QCOMPARE(b.value(u"stretch"_s).toString(), u"linear"_s);
    QCOMPARE(b.value(u"percent"_s).toDouble(), 99.5);
    QCOMPARE(b.value(u"dpi"_s).toInt(), 200);
    QCOMPARE(b.value(u"width_in"_s).toDouble(), 8.0);
    QCOMPARE(b.value(u"height_in"_s).toDouble(), 6.5);
    QVERIFY(b.value(u"add_grid"_s).toBool());
    QVERIFY(b.value(u"add_colorbar"_s).toBool());
    QVERIFY(b.value(u"crop"_s).toBool());
    QCOMPARE(b.value(u"title"_s).toString(), QString());
    QCOMPARE(b.value(u"frame"_s).toString(), u"native"_s);
    // Nothing is added to the figure the tool always made.
    QVERIFY(!b.value(u"beam"_s).toBool());
    QVERIFY(!b.value(u"scale_bar"_s).toBool());
    QVERIFY(!b.value(u"compass"_s).toBool());
    QVERIFY(b.value(u"regions"_s).toArray().isEmpty());
    QVERIFY(!b.contains(u"vmin"_s));
    QCOMPARE(b.value(u"output_basename"_s).toString(), u"field_figure.png"_s);
}

void TestPublicationFigure::everyOptionReachesTheBody()
{
    vf::Options o;
    o.cmap = u"Blues_r"_s;
    o.stretch = u"power"_s;
    o.gamma = 2.5;
    o.percent = 98.0;
    o.title = u"NGC 5135"_s;
    o.xlabel = u"RA"_s;
    o.ylabel = u"Dec"_s;
    o.fontFamily = u"serif"_s;
    o.titleSize = 18;
    o.labelSize = 14;
    o.tickSize = 9;
    o.colorbarLabelSize = 12;
    o.grid = false;
    o.frame = u"galactic"_s;
    o.tickFormat = u"degrees"_s;
    o.colorbar = true;
    o.colorbarPosition = u"bottom"_s;
    o.colorbarLabel = u"Jy/beam"_s;
    o.beam = true;
    o.beamPosition = u"top-left"_s;
    o.scaleBar = true;
    o.scaleBarLength = 10.0;
    o.scaleBarUnit = u"arcmin"_s;
    o.scaleBarPosition = u"top-right"_s;
    o.compass = true;
    o.compassPosition = u"bottom-right"_s;
    o.widthIn = 5.5;
    o.heightIn = 4.0;
    o.dpi = 300;
    o.crop = false;
    o.format = u"pdf"_s;
    const QJsonObject b = body(o);
    QCOMPARE(b.value(u"cmap"_s).toString(), u"Blues_r"_s);
    QCOMPARE(b.value(u"stretch"_s).toString(), u"power"_s);
    QCOMPARE(b.value(u"gamma"_s).toDouble(), 2.5);
    QCOMPARE(b.value(u"percent"_s).toDouble(), 98.0);
    QCOMPARE(b.value(u"title"_s).toString(), u"NGC 5135"_s);
    QCOMPARE(b.value(u"xlabel"_s).toString(), u"RA"_s);
    QCOMPARE(b.value(u"ylabel"_s).toString(), u"Dec"_s);
    QCOMPARE(b.value(u"font_family"_s).toString(), u"serif"_s);
    QCOMPARE(b.value(u"title_size"_s).toDouble(), 18.0);
    QCOMPARE(b.value(u"label_size"_s).toDouble(), 14.0);
    QCOMPARE(b.value(u"tick_size"_s).toDouble(), 9.0);
    QCOMPARE(b.value(u"colorbar_label_size"_s).toDouble(), 12.0);
    QVERIFY(!b.value(u"add_grid"_s).toBool());
    QCOMPARE(b.value(u"frame"_s).toString(), u"galactic"_s);
    QCOMPARE(b.value(u"tick_format"_s).toString(), u"degrees"_s);
    QCOMPARE(b.value(u"colorbar_position"_s).toString(), u"bottom"_s);
    QCOMPARE(b.value(u"colorbar_label"_s).toString(), u"Jy/beam"_s);
    QVERIFY(b.value(u"beam"_s).toBool());
    QCOMPARE(b.value(u"beam_position"_s).toString(), u"top-left"_s);
    QVERIFY(b.value(u"scale_bar"_s).toBool());
    QCOMPARE(b.value(u"scale_bar_length"_s).toDouble(), 10.0);
    QCOMPARE(b.value(u"scale_bar_unit"_s).toString(), u"arcmin"_s);
    QCOMPARE(b.value(u"scale_bar_position"_s).toString(), u"top-right"_s);
    QVERIFY(b.value(u"compass"_s).toBool());
    QCOMPARE(b.value(u"compass_position"_s).toString(), u"bottom-right"_s);
    QCOMPARE(b.value(u"width_in"_s).toDouble(), 5.5);
    QCOMPARE(b.value(u"height_in"_s).toDouble(), 4.0);
    QCOMPARE(b.value(u"dpi"_s).toInt(), 300);
    QVERIFY(!b.value(u"crop"_s).toBool());
    QCOMPARE(b.value(u"output_basename"_s).toString(), u"field_figure.pdf"_s);
}

void TestPublicationFigure::theWindowsRangeIsSentOnlyWhenUsed()
{
    vf::Options o;
    o.vmin = -0.1;
    o.vmax = 2.0;
    QVERIFY(!body(o).contains(u"vmin"_s));   // not asked for
    o.useRange = true;
    QCOMPARE(body(o).value(u"vmin"_s).toDouble(), -0.1);
    QCOMPARE(body(o).value(u"vmax"_s).toDouble(), 2.0);
    o.vmax = -1.0;                            // an inverted range is the backend's to refuse, not sent
    QVERIFY(!body(o).contains(u"vmax"_s));
}

void TestPublicationFigure::theRangeTravelsWithTheUnitItIsIn()
{
    // A map of MJy/sr shown as Jy/sr: the window's range is 6.96e8..2.2e9, which the
    // backend reads in the unit it is told (issue #856), not in the file's.
    vf::Options o;
    o.useRange = true;
    o.vmin = 6.96e8;
    o.vmax = 2.2e9;
    QVERIFY(!body(o).contains(u"value_scale"_s));   // the file's own unit: nothing to say
    o.valueScale = 1e6;
    o.valueUnit = u"Jy/sr"_s;
    const QJsonObject b = body(o);
    QCOMPARE(b.value(u"value_scale"_s).toDouble(), 1e6);
    QCOMPARE(b.value(u"value_unit"_s).toString(), u"Jy/sr"_s);
    QCOMPARE(b.value(u"vmin"_s).toDouble(), 6.96e8);   // still the window's, in that unit
    // the range in the file's unit, as the backend takes it back
    QVERIFY(std::abs(b.value(u"vmin"_s).toDouble() / b.value(u"value_scale"_s).toDouble() - 696.0)
            < 1e-9);
    o.valueScale = 0.0;   // a scale that is no scale is not sent
    QVERIFY(!body(o).contains(u"value_scale"_s));
}

void TestPublicationFigure::aLayerIsDrawnInTheUnitItIsShownIn()
{
    // Issue #915: a layer of MJy/sr shown as Jy/sr has its colour range in Jy/sr
    // (6.09e8..1.21e9) while the backend reads the file's MJy/sr. The figure must say so,
    // or every pixel falls below the range and the picture is black.
    // The base image follows the dataset's display scale, another layer its own.
    QCOMPARE(vf::shownScaleOfFigureLayer(true, 1e6, 1.0), 1e6);
    QCOMPARE(vf::shownScaleOfFigureLayer(false, 1.0, 1e6), 1e6);
    QCOMPARE(vf::shownScaleOfFigureLayer(false, 1e6, 1.0), 1.0);   // the base's choice is not its

    vf::Options o;
    o.useRange = true;
    o.vmin = 6.09e8;
    o.vmax = 1.21e9;
    vf::drawInShownUnit(o, vf::shownScaleOfFigureLayer(false, 1.0, 1e6), u"Jy/sr"_s);
    const QJsonObject b = body(o);
    QCOMPARE(b.value(u"value_scale"_s).toDouble(), 1e6);
    QCOMPARE(b.value(u"value_unit"_s).toString(), u"Jy/sr"_s);
    // the range is the window's, in Jy/sr; the backend multiplies its MJy/sr pixels by the
    // scale, so they land in it: 609 MJy/sr * 1e6 is the range's lower edge
    QCOMPARE(b.value(u"vmin"_s).toDouble(), 609.0 * b.value(u"value_scale"_s).toDouble());
    QCOMPARE(b.value(u"vmax"_s).toDouble(), 1210.0 * b.value(u"value_scale"_s).toDouble());

    // A layer in its own unit says nothing; a scale that is no scale is ignored.
    vf::Options native;
    vf::drawInShownUnit(native, 1.0, u"MJy/sr"_s);
    QCOMPARE(native.valueScale, 1.0);
    QVERIFY(native.valueUnit.isEmpty());
    for (double bad : { 0.0, -2.0, std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::quiet_NaN() }) {
        vf::drawInShownUnit(native, bad, u"x"_s);
        QCOMPARE(native.valueScale, 1.0);
    }
}

void TestPublicationFigure::aPreviewHasNoFileAndAFigureHasItsFormat()
{
    vf::Options o;
    o.format = u"svg"_s;
    const QJsonObject preview = vf::requestBody(u"ds1"_s, o, {}, true, u"x"_s, 640);
    QVERIFY(preview.value(u"preview"_s).toBool());
    QCOMPARE(preview.value(u"preview_px"_s).toInt(), 640);
    QVERIFY(!preview.contains(u"output_basename"_s));
    const QJsonObject figure = vf::requestBody(u"ds1"_s, o, {}, false, u"x"_s);
    QVERIFY(!figure.value(u"preview"_s).toBool());
    QCOMPARE(figure.value(u"output_basename"_s).toString(), u"x.svg"_s);
    QCOMPARE(vf::outputName(QString(), QString()), u"figure.png"_s);
}

void TestPublicationFigure::overlaysAreSentOnlyWhenChosen()
{
    vf::Overlays ov;
    ov.contourSources.push_back(square(1.0, u"#ff0000"_s, true));
    ov.regions = QJsonArray{ QJsonObject{ { "shape", "circle" } } };
    ov.annotations = QJsonArray{ QJsonObject{ { "shape", "text" } }, QJsonObject{ { "shape", "vector" } } };
    vf::Options o;
    QCOMPARE(body(o, ov).value(u"regions"_s).toArray().size(), 0);
    o.annotations = true;
    QCOMPARE(body(o, ov).value(u"regions"_s).toArray().size(), 2);
    o.regions = true;
    QCOMPARE(body(o, ov).value(u"regions"_s).toArray().size(), 3);
    o.contours = true;
    QCOMPARE(body(o, ov).value(u"regions"_s).toArray().size(), 4);   // one closed contour line
}

void TestPublicationFigure::annotationsAreCanonicalTextAndVectors()
{
    const QJsonArray a = vf::noteRegions({ { false, u"Nucleus"_s, 9, 19, 0, 0 },
                                           { true, u"jet"_s, 10, 20, 13, 24 },
                                           { true, QString(), 5, 5, 5, 5 } });   // a zero-length arrow: nothing
    QCOMPARE(a.size(), 3);   // the text, the arrow and its text
    const QJsonObject text = a.at(0).toObject();
    QCOMPARE(text.value(u"shape"_s).toString(), u"text"_s);
    QCOMPARE(text.value(u"frame"_s).toString(), u"image"_s);
    QCOMPARE(text.value(u"center"_s).toArray().at(0).toDouble(), 10.0);   // 0-based window pixels, 1-based file pixels
    QCOMPARE(text.value(u"center"_s).toArray().at(1).toDouble(), 20.0);
    QCOMPARE(text.value(u"text"_s).toString(), u"Nucleus"_s);
    const QJsonObject arrow = a.at(1).toObject();
    QCOMPARE(arrow.value(u"shape"_s).toString(), u"vector"_s);
    QCOMPARE(arrow.value(u"length"_s).toDouble(), 5.0);                   // from the label to the tip
    QVERIFY(std::abs(arrow.value(u"angle_deg"_s).toDouble() - std::atan2(4.0, 3.0) * 180 / M_PI) < 1e-9);
    QCOMPARE(a.at(2).toObject().value(u"text"_s).toString(), u"jet"_s);
}

void TestPublicationFigure::hiddenRegionsStayOut()
{
    visivo::regions::Region shown, hidden;
    shown.shape = hidden.shape = visivo::regions::Shape::Circle;
    shown.center = { 4, 5 };
    shown.radius = 3;
    shown.color = u"#00ff00"_s;
    hidden.visible = false;
    const QJsonArray r = vf::regionRegions({ shown, hidden });
    QCOMPARE(r.size(), 1);
    const QJsonObject c = r.at(0).toObject();
    QCOMPARE(c.value(u"shape"_s).toString(), u"circle"_s);
    QCOMPARE(c.value(u"center"_s).toArray().at(0).toDouble(), 5.0);   // 1-based
    QCOMPARE(c.value(u"props"_s).toObject().value(u"color"_s).toString(), u"#00ff00"_s);
}

void TestPublicationFigure::contourLinesKeepTheirColourWidthAndDash()
{
    const QJsonArray lines = vf::contourRegions({ square(-1.0, u"#0000ff"_s, true),
                                                  square(2.0, u"#ff0000"_s, true) });
    QCOMPARE(lines.size(), 2);
    const QJsonObject neg = lines.at(0).toObject();
    QCOMPARE(neg.value(u"shape"_s).toString(), u"polygon"_s);
    QCOMPARE(neg.value(u"points"_s).toArray().size(), 4);
    QCOMPARE(neg.value(u"points"_s).toArray().at(0).toArray().size(), 2);
    const QJsonObject np = neg.value(u"props"_s).toObject();
    QCOMPARE(np.value(u"color"_s).toString(), u"#0000ff"_s);
    QCOMPARE(np.value(u"width"_s).toDouble(), 2.5);
    QVERIFY(np.value(u"dash"_s).toBool());                            // a negative level is dashed
    QVERIFY(!lines.at(1).toObject().value(u"props"_s).toObject().contains(u"dash"_s));
}

void TestPublicationFigure::contourLinesAreJoinedOnceAndKept()
{
    vf::Overlays ov;
    ov.contourSources.push_back(square(1.0, u"#ff0000"_s, false));
    const QJsonArray first = ov.contours();
    ov.contourSources.clear();   // the cache, not the sources, answers from here
    QCOMPARE(ov.contours(), first);
    QVERIFY(!first.isEmpty());
}

void TestPublicationFigure::colourMapsOfTheWindowMapToTheBackendsOrInferno()
{
    // What the backend answered for the viewer's registry: the dialog's list.
    const QStringList available = vf::orderedColourMaps(
            { u"Purples"_s, u"Glow"_s, u"Blues_r"_s, u"Viridis"_s, u"CoolWarm"_s, u"Inferno"_s });
    // The uniform maps first, the rest alphabetically.
    QCOMPARE(available, (QStringList{ u"Inferno"_s, u"Viridis"_s, u"CoolWarm"_s, u"Blues_r"_s,
                                      u"Glow"_s, u"Purples"_s }));
    QCOMPARE(vf::colourMapFor(u"CoolWarm"_s, available), u"CoolWarm"_s);
    QCOMPARE(vf::colourMapFor(u"coolwarm"_s, available), u"CoolWarm"_s);
    QCOMPARE(vf::colourMapFor(u"Glow"_s, available), u"Glow"_s);      // the backend's stand-in
    QCOMPARE(vf::colourMapFor(u"Purples"_s, available), u"Purples"_s);
    QCOMPARE(vf::colourMapFor(u"Rainbow"_s, available), u"Inferno"_s);   // not offered: Inferno
    QCOMPARE(vf::colourMapFor(u"MyLut"_s, available), u"Inferno"_s);
    QCOMPARE(vf::colourMapFor(QString(), available), u"Inferno"_s);
    QVERIFY(vf::orderedColourMaps({}).isEmpty());
}

namespace {
BackendFigureColourMaps answerOf(std::initializer_list<std::tuple<const char *, bool, const char *>> maps,
                                 QStringList extra)
{
    BackendFigureColourMaps a;
    a.valid = true;
    for (const auto &[name, exact, drawn] : maps)
        a.maps.append({ QString::fromLatin1(name), exact, QString::fromLatin1(drawn) });
    a.extra = std::move(extra);
    return a;
}

QStringList labelsOf(const QList<vf::ColourMapChoice> &c)
{
    QStringList out;
    for (const auto &x : c)
        out << x.label;
    return out;
}
}   // namespace

void TestPublicationFigure::theDialogOpensWithTheWholeRegistryBeforeTheBackendAnswers()
{
    const QStringList registry{ u"Glow"_s, u"Viridis"_s, u"DefaultStep"_s, u"Inferno"_s };
    const auto before = vf::colourMapChoices(registry, BackendFigureColourMaps{}, u"Glow"_s, true);
    // Nothing narrowed, nothing flagged, no matplotlib extras yet; the window's table first.
    QCOMPARE(labelsOf(before), (QStringList{ u"Glow (window)"_s, u"Inferno"_s, u"Viridis"_s,
                                             u"DefaultStep"_s, u"Glow"_s }));
    for (const auto &c : before)
        QVERIFY(c.exact);
    QCOMPARE(before.first().kind, vf::ColourMapChoice::Kind::Window);
}

void TestPublicationFigure::aListThatReadsTheSameIsNotRebuilt()
{
    const QStringList registry{ u"Glow"_s, u"Viridis"_s, u"Inferno"_s };
    const auto a = vf::colourMapChoices(registry, BackendFigureColourMaps{}, u"Glow"_s, true);
    auto b = vf::colourMapChoices(registry, BackendFigureColourMaps{}, u"Glow"_s, true);
    QVERIFY(vf::sameColourMapChoices(a, b));
    // A map flagged as a stand-in, or one fewer, is a different list.
    b[1].exact = false;
    QVERIFY(!vf::sameColourMapChoices(a, b));
    b = a;
    b.removeLast();
    QVERIFY(!vf::sameColourMapChoices(a, b));
    QVERIFY(vf::sameColourMapChoices({}, {}));
}

void TestPublicationFigure::theBackendsAnswerNarrowsTheListAndFlagsStandIns()
{
    const QStringList registry{ u"Glow"_s, u"Viridis"_s, u"DefaultStep"_s, u"Inferno"_s,
                                u"Rainbow"_s };
    const auto answer = answerOf({ { "Glow", false, "hot" }, { "Viridis", true, "viridis" },
                                   { "Inferno", true, "inferno" }, { "Rainbow", false, "rainbow" } },
                                 { u"hot"_s, u"cubehelix"_s });
    // The window shows Glow: the backend draws it only as hot, so its own table comes first.
    const auto c = vf::colourMapChoices(registry, answer, u"Glow"_s, true);
    QCOMPARE(labelsOf(c), (QStringList{ u"Glow (window)"_s, u"Inferno"_s, u"Viridis"_s, u"Glow"_s,
                                        u"Rainbow"_s, u"hot"_s, u"cubehelix"_s }));   // DefaultStep gone
    QCOMPARE(c[0].kind, vf::ColourMapChoice::Kind::Window);
    QCOMPARE(c[3].kind, vf::ColourMapChoice::Kind::Registry);
    QVERIFY(!c[3].exact);
    QCOMPARE(c[3].drawnAs, u"hot"_s);
    QVERIFY(c[1].exact);
    // matplotlib's own maps come after the registry's, and are offered as they are.
    QCOMPARE(c[5].kind, vf::ColourMapChoice::Kind::Extra);
    QVERIFY(c[5].exact);
    // The note says what the figure will draw, only for a map that is approximated.
    QVERIFY(vf::approximationNote(c[3]).contains(u"matplotlib's hot"_s));
    QVERIFY(vf::approximationNote(c[3]).contains(u"not the same"_s));
    QVERIFY(vf::approximationNote(c[1]).isEmpty());
    QVERIFY(vf::approximationNote(c[0]).isEmpty());
    QVERIFY(vf::approximationNote(c[5]).isEmpty());
}

void TestPublicationFigure::theWindowsTableIsNotOfferedWhereTheNameIsExactOrThereIsNone()
{
    const QStringList registry{ u"Viridis"_s, u"Inferno"_s };
    const auto answer = answerOf({ { "Viridis", true, "viridis" }, { "Inferno", true, "inferno" } }, {});
    // The window's Viridis is matplotlib's own table: the registry entry serves.
    QCOMPARE(labelsOf(vf::colourMapChoices(registry, answer, u"viridis"_s, true)),
             (QStringList{ u"Inferno"_s, u"Viridis"_s }));
    // No table to send (a hand-made map under a baked stretch): nothing to offer for it.
    QCOMPARE(labelsOf(vf::colourMapChoices(registry, answer, u"MyLut"_s, false)),
             (QStringList{ u"Inferno"_s, u"Viridis"_s }));
    // An unnamed (hand-made) table that can be sent is offered as the window's colours.
    const auto unnamed = vf::colourMapChoices(registry, answer, QString(), true);
    QCOMPARE(labelsOf(unnamed), (QStringList{ u"Window colours"_s, u"Inferno"_s, u"Viridis"_s }));
    QCOMPARE(unnamed.first().kind, vf::ColourMapChoice::Kind::Window);
    QCOMPARE(unnamed.first().name, u"Inferno"_s);
}

void TestPublicationFigure::theWindowsTableAndTheScaleBarRuleReachTheBody()
{
    vf::Options o;
    o.cmap = u"Glow"_s;
    QVERIFY(!body(o).contains(u"lut"_s));          // a name alone: no table
    QJsonArray lut;
    for (int i = 0; i < 256; ++i)
        lut.append(QJsonArray{ i / 255.0, 0.0, 1.0 - i / 255.0 });
    o.lut = lut;
    QCOMPARE(body(o).value(u"lut"_s).toArray().size(), 256);
    QCOMPARE(body(o).value(u"cmap"_s).toString(), u"Glow"_s);

    // A typed length goes with a unit that was picked; with auto it is a round length.
    vf::Options s;
    s.scaleBar = true;
    s.scaleBarLength = 30.0;
    s.scaleBarUnit = u"auto"_s;
    QVERIFY(!vf::scaleBarLengthEnabled(s.scaleBarUnit));
    QCOMPARE(body(s).value(u"scale_bar_length"_s).toDouble(), 0.0);
    s.scaleBarUnit = u"arcsec"_s;
    QVERIFY(vf::scaleBarLengthEnabled(s.scaleBarUnit));
    QCOMPARE(body(s).value(u"scale_bar_length"_s).toDouble(), 30.0);
    QCOMPARE(body(s).value(u"scale_bar_unit"_s).toString(), u"arcsec"_s);
}

void TestPublicationFigure::theColourMapLookupIsNotAHeavyJob()
{
    // The long timeout (16 min) and the status bar's "N running" match on path
    // fragments: the listing must stay clear of them, and does not.
    const QString lookup = u"/v1/products/figure_colour_maps"_s;
    QVERIFY(!BackendClient::isHeavyPath(lookup));
    QCOMPARE(BackendClient::requestTimeoutForPath(lookup).count(), 15000);
    // The render is a heavy path; the name the listing had first matched it, which is
    // why it was renamed.
    QVERIFY(BackendClient::isHeavyPath(u"/v1/products/publication_figure"_s));
    QVERIFY(BackendClient::isHeavyPath(u"/v1/products/publication_figure/colour_maps"_s));
    QCOMPARE(BackendClient::requestTimeoutForPath(u"/v1/products/publication_figure"_s).count(),
             960000);
}

void TestPublicationFigure::theClientReadsTheColourMapAnswer()
{
    FigureServer backend(QJsonDocument(QJsonObject{
            { "maps", QJsonArray{ QJsonObject{ { "name", "Glow" }, { "exact", false },
                                               { "drawn_as", "hot" } },
                                  QJsonObject{ { "name", "Viridis" }, { "exact", true },
                                               { "drawn_as", "viridis" } } } },
            { "extra", QJsonArray{ u"cubehelix"_s } } }).toJson());
    const BackendClient client(backend.url(), u"tok"_s);
    const BackendFigureColourMaps r =
            client.publicationFigureColourMaps({ u"Glow"_s, u"Viridis"_s, u"DefaultStep"_s });
    QVERIFY(r.valid);
    QCOMPARE(backend.requestLine, QByteArray("POST /v1/products/figure_colour_maps HTTP/1.1"));
    QCOMPARE(QJsonDocument::fromJson(backend.requestBody).object().value(u"names"_s).toArray().size(), 3);
    QCOMPARE(r.maps.size(), 2);
    QCOMPARE(r.maps[0].name, u"Glow"_s);
    QVERIFY(!r.maps[0].exact);
    QCOMPARE(r.maps[0].drawnAs, u"hot"_s);
    QVERIFY(r.maps[1].exact);
    QCOMPARE(r.extra, QStringList{ u"cubehelix"_s });
}

void TestPublicationFigure::anOlderBackendGivesNoColourMapAnswer()
{
    // 404 on the route (a backend without it): not valid, so the dialog keeps the registry.
    FigureServer backend(QByteArray{});
    const BackendClient client(backend.url() + u"/x"_s, u"tok"_s);
    QVERIFY(!client.publicationFigureColourMaps({ u"Glow"_s }).valid);
}

void TestPublicationFigure::theWindowsFrameIsTheFiguresFrame()
{
    QCOMPARE(vf::frameForWindow(false, false), u"native"_s);
    QCOMPARE(vf::frameForWindow(true, false), u"galactic"_s);
    QCOMPARE(vf::frameForWindow(false, true), u"ecliptic"_s);
    // The body carries it and the default scale bar unit is the backend's automatic one.
    vf::Options o;
    o.frame = vf::frameForWindow(false, true);
    QCOMPARE(body(o).value(u"frame"_s).toString(), u"ecliptic"_s);
    QCOMPARE(body(vf::Options{}).value(u"scale_bar_unit"_s).toString(), u"auto"_s);
}

void TestPublicationFigure::formatsAreThoseTheBackendWrites()
{
    QStringList keys;
    for (const auto &f : vf::formats())
        keys << QString::fromLatin1(f.key);
    QCOMPARE(keys, (QStringList{ u"png"_s, u"pdf"_s, u"svg"_s, u"eps"_s }));
}

void TestPublicationFigure::theClientPostsTheBodyAndReadsThePreview()
{
    const QByteArray png = QByteArray("\x89PNG\r\n\x1a\nxyz", 11);
    FigureServer backend(QJsonDocument(QJsonObject{
            { "valid", true }, { "has_wcs", true }, { "width", 200 }, { "height", 160 },
            { "format", "png" }, { "regions_drawn", 4 },
            { "notes", QJsonArray{ u"Beam: the header has no BMAJ/BMIN."_s } },
            { "png_base64", QString::fromLatin1(png.toBase64()) } }).toJson());
    QVERIFY(backend.server.isListening());
    const BackendClient client(backend.url(), u"tok"_s);
    vf::Options o;
    o.beam = true;
    const BackendPublicationFigureResult r = client.publicationFigure(body(o, {}, true));
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.png, png);
    QCOMPARE(r.regionsDrawn, 4);
    QCOMPARE(r.notes.size(), 1);
    QCOMPARE(r.width, 200);
    const QJsonObject sent = QJsonDocument::fromJson(backend.requestBody).object();
    QVERIFY(sent.value(u"preview"_s).toBool());
    QVERIFY(sent.value(u"beam"_s).toBool());
    QCOMPARE(sent.value(u"dataset_id"_s).toString(), u"ds1"_s);
}

void TestPublicationFigure::theClientReportsARefusal()
{
    FigureServer backend(R"({"valid": false, "error": "Font 'Nope' is not installed on the backend."})");
    const BackendClient client(backend.url(), u"tok"_s);
    const BackendPublicationFigureResult r = client.publicationFigure(body({}));
    QVERIFY(!r.valid);
    QVERIFY(r.error.contains(u"not installed"_s));
    QVERIFY(r.png.isEmpty());
}

void TestPublicationFigure::optionsSurviveTheRowThatKeepsThem()
{
    // The options a figure was rendered with are kept with its Session Data row, and
    // opening the row puts the dialog back as it was left (#861).
    vf::Options o;
    o.cmap = u"Viridis"_s;
    o.stretch = u"asinh"_s;
    o.percent = 98.0;
    o.useRange = true;
    o.vmin = -0.002;
    o.vmax = 0.4;
    o.title = u"NGC 3190, HI"_s;
    o.frame = u"galactic"_s;
    o.beam = true;
    o.scaleBar = true;
    o.scaleBarLength = 120.0;
    o.dpi = 300;
    o.format = u"pdf"_s;
    o.contours = true;
    o.lut = QJsonArray{ QJsonArray{ 0.0, 0.0, 0.0 } };   // the window's table is not kept
    const vf::Options back = vf::optionsFromMap(vf::optionsToMap(o));
    QCOMPARE(back.cmap, o.cmap);
    QCOMPARE(back.stretch, o.stretch);
    QCOMPARE(back.percent, o.percent);
    QCOMPARE(back.useRange, true);
    QCOMPARE(back.vmin, o.vmin);
    QCOMPARE(back.vmax, o.vmax);
    QCOMPARE(back.title, o.title);
    QCOMPARE(back.frame, o.frame);
    QCOMPARE(back.beam, true);
    QCOMPARE(back.scaleBarLength, 120.0);
    QCOMPARE(back.dpi, 300);
    QCOMPARE(back.format, u"pdf"_s);
    QCOMPARE(back.contours, true);
    QVERIFY(back.lut.isEmpty());
    // A record without a key (an older build) keeps the base's value for it.
    vf::Options base;
    base.dpi = 150;
    QVariantMap partial;
    partial.insert(u"cmap"_s, u"Magma"_s);
    const vf::Options mixed = vf::optionsFromMap(partial, base);
    QCOMPARE(mixed.cmap, u"Magma"_s);
    QCOMPARE(mixed.dpi, 150);
}

void TestPublicationFigure::anRgbCompositeGoesInTheBodyWithItsChannels()
{
    vf::Options o;
    vf::Overlays ov;
    vf::RgbComposite rgb;
    rgb.channels = { { u"Hi-GAL 70"_s, u"#000000"_s, u"#ff0000"_s, 0.0, 2.0, u"Jy/pix"_s },
                     { u"Hi-GAL 160"_s, u"#000000"_s, u"#0000ff"_s, -1.0, 1.0, u"Jy/pix"_s } };
    rgb.channels[1].stretch = QString::fromLatin1(LutScale::figureName(LutScale::Mode::Power));
    rgb.channels[1].gamma = 2.5;
    QCOMPARE(QString::fromLatin1(LutScale::figureName(LutScale::Mode::Square)), u"squared"_s);
    QCOMPARE(QString::fromLatin1(LutScale::figureName(LutScale::Mode::Linear)), u"linear"_s);
    QList<int> sizesAsked;
    rgb.makePng = [&sizesAsked](int maxSide) {
        sizesAsked.append(maxSide);
        return QByteArray("PNG") + QByteArray::number(maxSide);
    };

    // The figure of the file: a picture the size of the figure (8 in at 200 dpi),
    // made once however often it is asked.
    const QJsonObject file = vf::requestBody(u"ds1"_s, o, ov, false, u"f"_s, 800, &rgb);
    vf::requestBody(u"ds1"_s, o, ov, false, u"f"_s, 800, &rgb);
    QCOMPARE(sizesAsked, QList<int>{ 1600 });
    QCOMPARE(QByteArray::fromBase64(file.value("rgb_png_base64").toString().toLatin1()),
             QByteArray("PNG1600"));
    const QJsonArray channels = file.value("rgb_channels").toArray();
    QCOMPARE(channels.size(), 2);
    QCOMPARE(channels.at(0).toObject().value("name").toString(), u"Hi-GAL 70"_s);
    QCOMPARE(channels.at(1).toObject().value("high_color").toString(), u"#0000ff"_s);
    QCOMPARE(channels.at(1).toObject().value("vmin").toDouble(), -1.0);
    // A channel names the stretch of its layer; one that sets none is linear (#922).
    QCOMPARE(channels.at(0).toObject().value("stretch").toString(), u"linear"_s);
    QCOMPARE(channels.at(0).toObject().value("gamma").toDouble(), 1.0);
    QCOMPARE(channels.at(1).toObject().value("stretch").toString(), u"power"_s);
    QCOMPARE(channels.at(1).toObject().value("gamma").toDouble(), 2.5);

    // The preview needs no more than its own pixels: a reduced picture.
    const QJsonObject preview = vf::requestBody(u"ds1"_s, o, ov, true, {}, 800, &rgb);
    QCOMPARE(sizesAsked, (QList<int>{ 1600 }));
    QVERIFY(preview.contains("rgb_png_base64"));

    // A window with no composite sends none: the dataset's colour map is the figure.
    const QJsonObject plain = vf::requestBody(u"ds1"_s, o, ov, false, u"f"_s);
    QVERIFY(!plain.contains("rgb_png_base64"));
    QVERIFY(!plain.contains("rgb_channels"));
}

void TestPublicationFigure::cataloguesAreLinesAndPolygonsInTheirOwnColour()
{
    // A cross (two arms), an ellipse that comes back to its first point, a filament, and a
    // run with a vertex that is not a number.
    const std::vector<vf::CataloguePolyline> lines{
        { { { 1.0, 2.0 }, { 3.0, 2.0 } }, u"#ff7326"_s },
        { { { 0.0, 0.0 }, { 4.0, 0.0 }, { 4.0, 4.0 }, { 0.0, 0.0 } }, u"#46dc78"_s },
        { { { 0.0, 0.0 }, { 1.0, 1.0 }, { 2.0, 0.0 } }, u"#5aaaff"_s },
        { { { 0.0, 0.0 }, { std::nan(""), 1.0 } }, u"#ffffff"_s } };
    const QJsonArray out = vf::catalogueRegions(lines);
    QCOMPARE(out.size(), 3);
    QCOMPARE(out.at(0).toObject().value(u"shape"_s).toString(), u"line"_s);
    QCOMPARE(out.at(1).toObject().value(u"shape"_s).toString(), u"polygon"_s);
    // The repeated closing vertex is dropped, the pixels are 1-based.
    const QJsonArray ring = out.at(1).toObject().value(u"points"_s).toArray();
    QCOMPARE(ring.size(), 3);
    QCOMPARE(ring.at(0).toArray().at(0).toDouble(), 1.0);
    QCOMPARE(out.at(2).toObject().value(u"props"_s).toObject().value(u"color"_s).toString(),
             u"#5aaaff"_s);

    // They are sent only when chosen, with the other overlays.
    vf::Overlays ov;
    ov.catalogues = out;
    vf::Options o;
    QCOMPARE(body(o, ov).value(u"regions"_s).toArray().size(), 0);
    o.catalogues = true;
    QCOMPARE(body(o, ov).value(u"regions"_s).toArray().size(), 3);
    // And the choice is remembered with the figure's other options.
    QVERIFY(vf::optionsFromMap(vf::optionsToMap(o), vf::Options{}).catalogues);
}

void TestPublicationFigure::everyCatalogueOverlayAppearsWhenTheFigureIsOverBudget()
{
    // A big overlay (1000 outlines of 49 vertices) and a small one (10 of 2), budget 5000.
    std::vector<std::vector<std::size_t>> sizes{ std::vector<std::size_t>(1000, 49),
                                                 std::vector<std::size_t>(10, 2) };
    const auto keep = vf::thinForBudget(sizes, 5000);
    const auto kept = [&](std::size_t l) {
        std::size_t outlines = 0, vertices = 0;
        for (std::size_t p = 0; p < keep[l].size(); ++p)
            if (keep[l][p]) {
                ++outlines;
                vertices += sizes[l][p];
            }
        return std::pair<std::size_t, std::size_t>(outlines, vertices);
    };
    // The small one is whole; the big one gets what is left and still appears, spread over
    // its length rather than cut after the first outlines.
    QCOMPARE(kept(1).first, std::size_t(10));
    QVERIFY(kept(0).first > 0);
    QVERIFY(kept(0).second + kept(1).second <= 5000 + 49);
    QVERIFY(std::count(keep[0].begin() + 900, keep[0].end(), true) > 0);   // the last tenth too
    QVERIFY(std::count(keep[0].begin(), keep[0].begin() + 100, true) > 0);  // and the first
    // Under the budget nothing is dropped.
    const auto all = vf::thinForBudget(sizes, 1'000'000);
    QVERIFY(std::all_of(all[0].begin(), all[0].end(), [](bool b) { return b; }));
    // Outlines each longer than the overlay's share (two such overlays split 1000 vertices):
    // the smallest outline of one stays so it is not lost, and the other gives way, since
    // both together would be over the budget.
    const std::vector<std::vector<std::size_t>> crowded{ { 900, 700 }, { 900, 700 } };
    const auto kept2 = vf::thinForBudget(crowded, 1000);
    QVERIFY(kept2[0][1] && !kept2[0][0]);
    QVERIFY(!kept2[1][0] && !kept2[1][1]);
    // Nothing is kept that the budget cannot hold at all.
    QVERIFY(!vf::thinForBudget(crowded, 600)[0][1]);
    // Seven overlays of one long outline each: as many as the budget holds, not all of them.
    const std::vector<std::vector<std::size_t>> many(7, std::vector<std::size_t>{ 500 });
    const auto fewer = vf::thinForBudget(many, 2000);
    QCOMPARE(std::count_if(fewer.begin(), fewer.end(), [](const std::vector<bool> &k) { return k[0]; }), 4);
    // Two equally big overlays share the budget equally.
    std::vector<std::vector<std::size_t>> twins{ std::vector<std::size_t>(500, 10),
                                                 std::vector<std::size_t>(500, 10) };
    const auto half = vf::thinForBudget(twins, 5000);
    const auto count = [&](std::size_t l) { return std::count(half[l].begin(), half[l].end(), true); };
    QVERIFY(std::abs(int(count(0)) - int(count(1))) <= 1);
    QVERIFY(count(0) > 0);
}
