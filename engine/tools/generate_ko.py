"""Generate the C++ UI dictionary and the shared UI font. Run with Python and fontTools.
Pass the upstream Google Fonts ofl/notosanskr/NotoSansKR[wght].ttf as the only argument.
Without a font path only the C++ dictionary is refreshed.
"""
import json
from pathlib import Path
import sys

engine = Path(__file__).resolve().parents[1]
frontend = engine / "frontend"
items = json.loads((engine / "i18n/ko.json").read_text(encoding="utf8"))
quote = lambda s: json.dumps(s, ensure_ascii=False)
hangul = sorted({ord(c) for v in items.values() for c in v if '\uac00' <= c <= '\ud7a3'})
header = """// Generated from i18n/ko.json by tools/generate_ko.py.
#pragma once
#include <string_view>
#include <unordered_map>

namespace ntr {
inline constexpr int ko_codes[] = {
"""
for i in range(0, len(hangul), 12):
    header += "    " + ", ".join(hex(k) for k in hangul[i:i+12]) + ",\n"
header += """};
inline const char* ko_lookup(std::string_view text) {
    static const std::unordered_map<std::string_view, const char*> words = {
"""
for en, ko in sorted(items.items()):
    header += f"        {{{quote(en)}, {quote(ko)}}},\n"
header += """    };
    const auto it = words.find(text);
    return it == words.end() ? nullptr : it->second;
}
}  // namespace ntr
"""
(frontend / "src/ko.hpp").write_text(header, encoding="utf8")
print(len(items), "translations,", len(hangul), "syllables")
if len(sys.argv) == 1:
    sys.exit()

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
from fontTools.ttLib.scaleUpem import scale_upem
from fontTools import subset
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.pens.recordingPen import DecomposingRecordingPen

# The font also has KS X 1001's syllables: a player's name and a file's path are not in the dictionary.
hangul = sorted(set(hangul) | {ord(bytes((a, b)).decode("euc-kr")) for a in range(0xB0, 0xC9) for b in range(0xA1, 0xFF)}
                | {ord(c) for c in "뢔쌰쎼쓔쬬"})  # (and the five more of the Korean game's font)
fonts = frontend / "res/fonts"
ui = TTFont(fonts / "Inter-Bold.ttf", recalcTimestamp=False)
kr = TTFont(sys.argv[1])
sub = subset.Subsetter()
sub.populate(unicodes=hangul)
sub.subset(kr)
instantiateVariableFont(kr, {"wght": 700}, inplace=True)
scale_upem(kr, ui["head"].unitsPerEm)
glyphs = kr.getGlyphSet()
cmap = kr.getBestCmap()
for code in hangul:
    key = cmap[code]
    name = f"uni{code:04X}"
    pen = DecomposingRecordingPen(glyphs)
    glyphs[key].draw(pen)
    outline = TTGlyphPen(None)
    pen.replay(outline)
    ui["glyf"][name] = outline.glyph()
    ui["hmtx"][name] = kr["hmtx"][key]
    for table in ui["cmap"].tables:
        if table.isUnicode() and table.format in (4, 12):
            table.cmap[code] = name
for rec in ui["name"].names:
    if rec.nameID in (1, 3, 4, 6, 16):
        rec.string = rec.toUnicode().replace("Inter", "TracksUI").encode(rec.getEncoding())
    elif rec.nameID == 0:
        rec.string = (rec.toUnicode() + "; " + (fonts / "NotoSansKR-OFL.txt").read_text(encoding="utf8").splitlines()[0]).encode(rec.getEncoding())
ui.save(fonts / "TracksUI-Bold.ttf")
