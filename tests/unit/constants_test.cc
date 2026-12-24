#include "support.h"
#include "features/capture/game_window.h"
#include "features/constants/constants.h"
#include "features/mods/mod_host.h"
#include <QDir>
#include <QPainter>
#include <QTemporaryDir>
#include <cmath>

namespace chu::tests {
static void checkDigitSize() {
  // Use the same glyph on both sides. Compare painted pixels rather than
  // relying on font point size, which varies with the monitor scale.
  for (auto size : {QSize(50, 41), QSize(72, 59), QSize(92, 54)}) {
    QImage badge(size, QImage::Format_RGB32);
    QPainter p(&badge);
    constants::paint(p, badge.rect(), {{}, "8.8", 0, 3, 247});
    p.end();
    std::vector<QRect> runs;
    bool gap = true;
    for (int x = 0; x < badge.width(); ++x) {
      QRect col;
      for (int y = 0; y < badge.height(); ++y)
        if (qRed(badge.pixel(x, y)) > 125) col |= QRect(x, y, 1, 1);
      if (!col.isEmpty()) {
        if (gap)
          runs.push_back(col);
        else
          runs.back() |= col;
      }
      gap = col.isEmpty();
    }
    check(runs.size() == 3, "integer, decimal point and fraction are distinct");
    check(std::abs(runs[2].width() - .55 * runs[0].width()) <= 1.5 &&
              std::abs(runs[2].height() - .55 * runs[0].height()) <= 1.5,
          "fraction is 45 percent smaller on both axes");
    check(std::abs(runs[2].bottom() - runs[0].bottom()) <= 1,
          "decimal bottom alignment");
  }
}
static void indexCancellationTests() {
  QTemporaryDir scratch(QDir::currentPath() + "/build/index-XXXXXX");
  check(scratch.isValid(), "isolated cover index");
  // A minimal 16 x 16 RGB565 DDS, independent of the installed game.
  Song song;
  song.jacket = Path(scratch.path().toStdWString()) / L"cover.dds";
  Bytes dds(128 + 16 * 16 * 2);
  std::copy_n("DDS ", 4, dds.begin());
  dds[12] = dds[16] = dds[88] = 16;
  dds[20] = 32;
  dds[80] = 0x40;
  dds[93] = 0xf8;
  dds[96] = 0xe0;
  dds[97] = 0x07;
  dds[100] = 0x1f;
  write(song.jacket, dds);
  auto songs = constants::Index::sources(std::array{song});
  song.jacket.clear();
  std::stop_source cancelled;
  cancelled.request_stop();
  check(constants::Index(songs, cancelled.get_token()).size() == 0 &&
            constants::Index(songs, {}).size() == 1,
        "stopped cover index does not affect a new build");
}

void constantTests() {
  using namespace chu::constants;
  indexCancellationTests();
  checkDigitSize();
  Song song;
  song.id = 2071;
  song.constants = {L"3.0", L"6.0", L"10.0", L"13.7", L"", L""};
  QImage jacket(96, 96, QImage::Format_RGB32);
  for (int y = 0; y < 96; ++y)
    for (int x = 0; x < 96; ++x)
      jacket.setPixel(x, y,
                      qRgb(30 + x * 2, 20 + 2 * y, 220 - 2 * std::min(x, y)));
  Index index;
  index.add(jacket, song);
  QImage frame(1920, 1080, QImage::Format_RGB32);
  frame.fill(Qt::white);
  auto paintCard = [&](QRect cover, QRect header, QPoint letter,
                       QPoint accent) {
    QPainter p(&frame);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(cover, jacket);
    p.fillRect(header, QColor("#f7f3e1"));
    p.fillRect(QRect(letter - QPoint(2, 3), QSize(5, 7)), QColor("#08344a"));
    p.fillRect(QRect(accent - QPoint(10, 10), QSize(21, 21)),
               QColor("#8118ce"));
  };
  paintCard({810, 392, 300, 300}, {763, 682, 76, 24}, {777, 694}, {788, 490});
  for (int x : {76, 386, 1242, 1552}) {
    QPainter p(&frame);
    p.fillRect(x, 468, 292, 279, QColor("#8118ce"));
    p.end();
    paintCard({x + 41, 490, 210, 210}, {x + 8, 693, 53, 17}, {x + 18, 701},
              {x + 270, 564});
  }
  paintCard({1373, 51, 116, 116}, {1751, 41, 96, 22}, {1774, 51}, {1637, 51});
  for (const auto size : {QSize(1920, 1080), QSize(1280, 720)}) {
    const auto native =
        frame.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    auto shot = native;
    mods::Host disabled;
    disabled.paintResult(shot);
    check(shot == native, "disabled overlay keeps the game level");
    index.paintResult(shot);
    auto expected = native;
    const QRect box = capture::physicalRect({1753, 63, 92, 54}, size);
    QPainter p(&expected);
    p.setClipRect(box);
    paint(p, box, {{}, "13.7", 2071, 3, 247});
    p.end();
    check(shot != native && shot == expected,
          "result only changes the level box at native resolution");
  }
  for (auto area : {selectionArea, trackArea}) {
    const auto region = frame.copy(area);
    const auto dc = CreateCompatibleDC(nullptr);
    auto bitmap = frame.toHBITMAP();
    auto previous = SelectObject(dc, bitmap);
    auto captured = readRegion(dc, area, frame.size());
    SelectObject(dc, previous);
    DeleteObject(bitmap);
    DeleteDC(dc);
    check(!captured.isNull() && captured.size() == region.size() &&
              captured.pixelColor(10, 10) == region.pixelColor(10, 10),
          "GDI region geometry");
    auto found = index.detect(captured, area);
    check(found.size() == (area == selectionArea ? 5 : 1),
          "all complete selection and result cards");
    QImage drawn = region;
    QPainter painter(&drawn);
    for (auto& label : found) {
      check(label.songId == 2071 && label.difficulty == 3 &&
                label.text == "13.7" && area.contains(label.box),
            "same MASTER constant on both screens");
      auto target = label.box.translated(-area.topLeft());
      paint(painter, target, label);
      check(region.copy(target) != drawn.copy(target),
            "constant painted in LEVEL field");
    }
    painter.end();
    check(index.detect(drawn, area).size() == found.size(),
          "visible numbers don't confuse identification");
    check(index.detect(region
                           .scaled(region.size() / 2, Qt::IgnoreAspectRatio,
                                   Qt::SmoothTransformation)
                           .scaled(region.size(), Qt::IgnoreAspectRatio,
                                   Qt::SmoothTransformation),
                       area)
                  .size() == found.size(),
          "resized window");
    check(index.detect({}, area).empty(), "no frame");
  }
  // A single session, from the carousel through GAME START to active
  // gameplay and results. Only changes to the jacket or difficulty matter.
  Index::TrackState session;
  auto ui = frame;
  int wideReads = 0;
  auto scan = [&] {
    return index.scan(session, [&](QRect region) {
      wideReads += region == selectionArea;
      return ui.copy(region);
    });
  };
  auto fill = [&](QRect rect, QColor c) {
    QPainter p(&ui);
    p.fillRect(rect, c);
  };
  fill(trackArea, Qt::white);
  check(scan().size() == 5 && !session.visible(), "carousel");
  const auto carousel = ui;
  // The same jacket has different EXPERT and ULTIMA levels. The bright
  // red stripe on the small ULTIMA frame crosses the old single probe.
  Index withUltima;
  auto striped = song;
  striped.constants[4] = L"13.5";
  withUltima.add(jacket, striped);
  for (int x : {76, 386, 1242, 1552}) {
    ui = carousel;
    auto sideLevel = [&](const Index& source) {
      for (const auto& label :
           source.detect(ui.copy(selectionArea), selectionArea))
        if (label.box.x() == x + 10) return label.text;
      return QString{};
    };
    auto border = [&](QColor color) {
      fill({x, 468, 292, 17}, color);
      fill({x, 485, 35, 203}, color);
      fill({x + 256, 485, 36, 203}, color);
    };
    border(QColor("#222222"));
    fill({x + 256, 512, 36, 90}, QColor("#ff3926"));
    fill({x, 590, 35, 98}, QColor("#ff3926"));
    fill({x + 256, 612, 36, 28}, QColor("#e496b3"));
    check(sideLevel(withUltima) == "13.5", "striped side card must use ULTIMA");
    check(sideLevel(index).isEmpty(),
          "missing ULTIMA must not fall back to EXPERT");
    border(QColor("#ff3926"));
    fill({x, 485, 35, 97}, QColor("#222222"));
    check(sideLevel(withUltima) == "10.0",
          "EXPERT tolerates isolated dark accents");
    fill({x, 468, 292, 17}, Qt::white);
    check(sideLevel(withUltima).isEmpty(),
          "no strict majority leaves the native badge intact");
  }
  ui = carousel;
  // Keep the simulated neighboring LEVEL headers intact to check that
  // only the panel pair suppresses the four side slots.
  fill({1241, 710, 292, 157}, QColor("#a467de"));
  check(scan().size() == 5, "one purple card does not imply the ready screen");
  fill({1551, 710, 292, 157}, QColor("#ffb312"));
  const auto settings = ui;
  for (int i = 0; i <= 32; ++i) {
    ui = settings;
    {
      QPainter p(&ui);
      p.setOpacity((16 - std::abs(16 - i)) / 16.);
      p.fillRect(748, 537, 424, 138, QColor("#728874"));
      p.fillRect(836, 556, 240, 88, QColor("#fffa42"));
    }
    auto levels = scan();
    check(levels.size() == 1 && levels.front().songId == song.id &&
              levels.front().text == "13.7" &&
              levels.front().box == QRect(765, 706, 72, 59),
          "GAME START fade must not hide the decimal or show adjacent levels");
  }
  fill({778, 480, 21, 21}, QColor("#de2b29"));
  auto expert = scan();
  check(expert.size() == 1 && expert.front().text == "10.0",
        "ready difficulty updates immediately");
  ui = carousel;
  check(scan().size() == 5,
        "return to selection restores neighboring cards immediately");
  fill({748, 537, 424, 138}, QColor("#728874"));
  fill({836, 556, 240, 88}, QColor("#fffa42"));
  auto ready = scan();
  check(ready.size() == 1 && ready[0].text == "13.7" &&
            ready[0].box == QRect(765, 706, 72, 59),
        "ready screen uses unobscured jacket and ignores adjacent settings");
  auto hidden = ui;
  fill({810, 392, 300, 145}, Qt::black);
  check(scan().empty(), "do not guess when upper part of jacket is hidden");
  ui = hidden;
  auto similar = jacket;
  {
    QPainter p(&similar);
    p.fillRect(0, 48, 96, 48, Qt::black);
  }
  Index twoCovers = index;
  auto other = song;
  other.id = 101;
  other.constants[3] = L"13.9";
  twoCovers.add(similar, other);
  check(twoCovers.detect(ui.copy(selectionArea), selectionArea).empty(),
        "reject indistinguishable top halves");
  ui = frame;
  wideReads = 0;
  for (int i = 0; i < 6; ++i) {
    fill(selectionArea, QColor::fromHsv(60 * i, 215, 200));
    fill({1500, 43, 94, 22}, QColor::fromHsv(60 * i, 240, 225));
    auto current = scan();
    check(current.size() == 1 && current[0].text == "13.7" &&
              current[0].box == QRect(1753, 63, 92, 54) && session.visible() &&
              wideReads == 0,
          "gameplay tracks the top panel only");
  }
  ui.setPixel(1637, 51, 0xffde2b29);
  auto changed = scan();
  check(changed.size() == 1 && changed[0].text == "10.0",
        "difficulty switch refreshes cached value");
  fill({1373, 51, 116, 116}, Qt::black);
  check(scan().empty(), "track change clears stale number");
  ui = frame;
  auto result = scan();
  check(result.size() == 1 && result[0].text == "13.7" && wideReads == 0,
        "result restores the correct track");
  ui.fill(Qt::black);
  check(scan().empty() && !session.visible(), "hide on leaving the track");
  for (const auto& item :
       std::array<std::pair<QRgb, int>, 5>{{{0xff19bf42, 0},
                                            {0xffef7808, 1},
                                            {0xffde2b29, 2},
                                            {0xff8118ce, 3},
                                            {0xff161516, 4}}}) {
    frame.setPixel(1637, 51, item.first);
    auto f = index.detect(frame.copy(trackArea), trackArea);
    if (item.second == 4)
      check(f.empty(), "absent ULTIMA must stay unchanged");
    else
      check(f.size() == 1 && f[0].text == QString::fromStdWString(
                                              song.constants[item.second]),
            "difficulty-specific value");
  }
  frame.setPixel(1637, 51, 0xff8118ce);
  auto duplicate = song;
  duplicate.id = 3000;
  duplicate.constants[3] = L"13.9";
  index.add(jacket, duplicate);
  auto uncertain = frame;
  index.paintResult(uncertain);
  check(uncertain == frame, "no stale constant on an ambiguous result");
  check(index.detect(frame.copy(trackArea), trackArea).empty(),
        "ambiguous jackets ignored");
  frame.fill(Qt::black);
  check(index.detect(frame.copy(selectionArea), selectionArea).empty(),
        "other screens ignored");
}
}  // namespace chu::tests
