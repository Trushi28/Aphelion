import codecs, re, unicodedata

ROWS, COLS = 100, 240

class Glass:
    def __init__(self):
        self.cell = [[" "] * COLS for _ in range(ROWS)]
        self.row = self.col = 0
        self.text = codecs.getincrementaldecoder("utf-8")("replace")
        self.rest = ""
        self.first = None

    def feed(self, data):
        s = self.rest + self.text.decode(data)
        self.rest = ""
        i = 0
        while i < len(s):
            c = s[i]
            if c == "\x1b":
                m = re.match(r"\x1b(?:\[([?!>=]?)([0-9;:]*)[ -/]*([@-~])|\][^\x07\x1b]*(?:\x07|\x1b\\)|P[^\x1b]*\x1b\\|[()][A-Z0-9]|([=>78DM]))", s[i:])
                if not m:
                    if len(s) - i > 64:
                        i += 1
                        continue
                    self.rest = s[i:]
                    return
                i += m.end()
                if m.group(4) == "D" and self.row + 1 < ROWS:
                    self.row += 1
                if m.group(1) == "?" and m.group(2) == "1049":
                    self.other(m.group(3) == "h")
                if m.group(3) and not m.group(1):
                    self.control(m.group(3), [int(x or 0) for x in m.group(2).replace(":", ";").split(";")])
                continue
            i += 1
            if c == "\n":
                if self.row + 1 < ROWS:
                    self.row += 1
            elif c == "\r":
                self.col = 0
            elif c == "\b":
                self.col = max(0, self.col - 1)
            elif c >= " " and self.col < COLS:
                wide = unicodedata.east_asian_width(c) in "WF"
                self.cell[self.row][self.col] = c
                self.col += 1
                if wide and self.col < COLS:
                    self.cell[self.row][self.col] = ""
                    self.col += 1

    def control(self, what, n):
        if what == "H":
            self.row = min(max(n[0], 1), ROWS) - 1
            self.col = min(max(n[1] if len(n) > 1 else 1, 1), COLS) - 1
        elif what == "J" and n[0] == 2:
            self.cell = [[" "] * COLS for _ in range(ROWS)]
        elif what == "K":
            self.cell[self.row][self.col:] = [" "] * (COLS - self.col)

    def other(self, on):
        if on and not self.first:
            self.first = (self.cell, self.row, self.col)
            self.cell = [[" "] * COLS for _ in range(ROWS)]
        elif not on and self.first:
            self.cell, self.row, self.col = self.first
            self.first = None

    def show(self):
        return "\n".join("".join(r).rstrip() for r in self.cell).rstrip()
