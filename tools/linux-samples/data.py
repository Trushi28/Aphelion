import lzma, random, sys

folder = sys.argv[1]
words = "banana\napple\ncherry\napple\napple\nmango\nbanana\n"
source = random.Random(3)
texts = {
    "words.txt": words,
    "edit.txt": words,
    "nums.txt": "".join("%d\n" % n for n in range(50, -21, -3)),
    "table.txt": "a:one:1\nb:two:20\nc:three:300\n",
    "big.txt": "".join("%08x %s\n" % (source.getrandbits(32), "line" * source.randrange(6)) for _ in range(60000)),
    "q.sql": """create table t(a integer primary key, b text);
with recursive c(x) as (select 1 union all select x + 1 from c where x < 2000) insert into t select x, hex(x * x) from c;
select sum(a), max(length(b)) from t;
create index i on t(b);
select a from t where b = hex(49);
""",
    "t.lua": """local t = {}
for i = 1, 10 do t[i] = i * i end
print(table.concat(t, " "))
for l in io.open("words.txt"):lines() do io.write(l:upper(), ";") end
print()
print(os.time() > 1e9, pcall(error, "x"))
""",
    "t.sh": """for i in a b c; do echo "item $i"; done
read x < words.txt; echo $x
f() { local n=$1; ((n < 2)) && { R=1; return; }; f $((n - 1)); R=$((R * n)); }
f 10; echo $R
echo out > made.txt; mapfile -t L < words.txt; echo ${#L[@]} ${L[2]}
test -f made.txt && echo yes
""",
    "t.json": '{"a":[1,{"b":"deep"}]}\n',
    "t.bc": "scale=30\n4*a(1)\n2^200\nquit\n",
    "t.mk": "all: one.out two.out\n\t@./ok\n%.out: words.txt\n\t./cp1 $< $@\nclean:\n\t./gone one.out two.out\n",
}
for name, text in texts.items():
    with open(folder + "/" + name, "w") as f:
        f.write(text)
with open(folder + "/words.xz", "wb") as f:
    f.write(lzma.compress(words.encode()))
