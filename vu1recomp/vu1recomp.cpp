// Traduce por adelantado los microprogramas de la VU1 y la VU0 a C++.
//   vu1recomp <ELF> <carpeta de salida> [desplazamiento minimo en el ELF] [desplazamiento de cada imagen de la VU0...]
// Un programa guardado sin paquete MPG se da a mano: vu0:<desplazamiento>:<direccion>:<bytes>[:entrada,entrada...] o vu1:...
// Busca los paquetes MPG del ejecutable, los une en imagenes y genera una funcion por imagen.
// Los retardos (MAC, CLIP, Q, P) se resuelven aqui: cada bloque se especializa por el estado de
// las tuberias con el que se llega a el, igual que lo calcula el interprete ciclo a ciclo.
#include <algorithm>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>
using std::string;
using std::vector;

static string F(const char *f, ...)
{
    char b[1024];
    va_list a;
    va_start(a, f);
    vsnprintf(b, sizeof b, f, a);
    va_end(a);
    return b;
}

struct Image
{
    uint32_t base = 0, head = 0, fileOffset = 0;
    vector<uint8_t> code;
    std::set<uint32_t> entries;
};

enum Pipe { None, Fmac, Lsu, Fdiv, Efu, Ialu, Branch, Kick };
struct Use
{
    struct { uint8_t r, l; } rd[3]{};
    int nr = 0;
    uint8_t wr = 0, wl = 0;
    uint16_t vir = 0, viw = 0;
    uint8_t accR = 0, accW = 0;
    int lat = 0, viLat = 0;
    Pipe pipe = None;
    bool waitQ = false, waitP = false, dly = false, bad = false;
    void R(int r, int l) { if (r && l) { rd[nr].r = r; rd[nr++].l = l; } }
    void W(int r, int l) { if (r && l) { wr = r; wl = l; } }
    void VR(int r) { if (r) vir |= 1u << r; }
    void VW(int r) { if (r) viw |= 1u << r; }
};

static int dest(uint32_t i) { return i >> 21 & 15; }
static int ft(uint32_t i) { return i >> 16 & 31; }
static int fs(uint32_t i) { return i >> 11 & 31; }
static int fd(uint32_t i) { return i >> 6 & 31; }
static int it(uint32_t i) { return i >> 16 & 15; }
static int is(uint32_t i) { return i >> 11 & 15; }
static int id(uint32_t i) { return i >> 6 & 15; }
static int imm11(uint32_t i) { return int32_t(i << 21) >> 21; }
static int imm15u(uint32_t i) { return int((i & 0x7FF) | (i >> 10 & 0x7800)); }
static int special(uint32_t i) { return int((i & 3) | (i >> 4 & 0x7C)); }
static int lane(int c) { return 8 >> c; }
static bool lowerNop(uint32_t l) { return l == 0 || l == 0x8000033Cu; }

// Operacion FMAC: tipo aritmetico y segundo operando.
struct Fm { enum K { No, Add, Sub, Madd, Msub, Mul, Max, Mini, Opm } k = No; enum B { Bc, Q, I, Vt, Cross } b = Vt; int bc = 0; };
static Fm fmOf(int op)
{
    Fm f;
    static const Fm::K g[7] = {Fm::Add, Fm::Sub, Fm::Madd, Fm::Msub, Fm::Max, Fm::Mini, Fm::Mul};
    if (op <= 0x1B) { f.k = g[op >> 2]; f.b = Fm::Bc; f.bc = op & 3; return f; }
    switch (op)
    {
    case 0x1C: return {Fm::Mul, Fm::Q}; case 0x1D: return {Fm::Max, Fm::I}; case 0x1E: return {Fm::Mul, Fm::I}; case 0x1F: return {Fm::Mini, Fm::I};
    case 0x20: return {Fm::Add, Fm::Q}; case 0x21: return {Fm::Madd, Fm::Q}; case 0x22: return {Fm::Add, Fm::I}; case 0x23: return {Fm::Madd, Fm::I};
    case 0x24: return {Fm::Sub, Fm::Q}; case 0x25: return {Fm::Msub, Fm::Q}; case 0x26: return {Fm::Sub, Fm::I}; case 0x27: return {Fm::Msub, Fm::I};
    case 0x28: return {Fm::Add, Fm::Vt}; case 0x29: return {Fm::Madd, Fm::Vt}; case 0x2A: return {Fm::Mul, Fm::Vt}; case 0x2B: return {Fm::Max, Fm::Vt};
    case 0x2C: return {Fm::Sub, Fm::Vt}; case 0x2D: return {Fm::Msub, Fm::Vt}; case 0x2E: return {Fm::Opm, Fm::Cross}; case 0x2F: return {Fm::Mini, Fm::Vt};
    }
    return f;
}
// Igual para el grupo especial que escribe en ACC.
static Fm fmAcc(int s)
{
    if ((s >= 0x10 && s <= 0x17) || s == 0x1D || s == 0x1F || s == 0x2B || s >= 0x2F) return {};
    return fmOf(s);
}

static Use upperUse(uint32_t u)
{
    Use x;
    x.pipe = Fmac;
    x.lat = 4;
    const int op = u & 63, d = dest(u);
    if (op <= 0x2F)
    {
        const Fm f = fmOf(op);
        x.R(fs(u), d);
        if (f.b == Fm::Bc) x.R(ft(u), lane(f.bc));
        else if (f.b == Fm::Vt) x.R(ft(u), d);
        else if (f.b == Fm::Cross) x.R(ft(u), 0xE);
        if (f.k == Fm::Madd || f.k == Fm::Msub || f.k == Fm::Opm) x.accR = d;
        x.W(fd(u), d);
        return x;
    }
    if (op < 0x3C) { x.bad = true; return x; }
    const int s = special(u);
    if (s == 0x2F || s == 0x30) return x;
    if (s == 0x1F) { x.R(fs(u), 0xE); x.R(ft(u), 1); return x; }
    if ((s >= 0x10 && s <= 0x17) || s == 0x1D) { x.R(fs(u), d); x.W(ft(u), d); return x; }
    const Fm f = fmAcc(s);
    if (f.k == Fm::No) { x.bad = true; return x; }
    x.R(fs(u), d);
    if (f.b == Fm::Bc) x.R(ft(u), lane(f.bc));
    else if (f.b == Fm::Vt) x.R(ft(u), d);
    else if (f.b == Fm::Cross) x.R(ft(u), 0xE);
    if (f.k == Fm::Madd || f.k == Fm::Msub) x.accR = d;
    x.accW = d;
    return x;
}

static Use lowerUse(uint32_t l)
{
    Use x;
    if (lowerNop(l)) return x;
    const int d = dest(l);
    auto set = [&](Pipe p, int lat) { x.pipe = p; x.lat = lat; };
    switch (l >> 25)
    {
    case 0x00: set(Lsu, 4); x.VR(is(l)); x.W(ft(l), d); return x;
    case 0x01: set(Lsu, 1); x.VR(it(l)); x.R(fs(l), d); return x;
    case 0x04: set(Lsu, 4); x.VR(is(l)); x.VW(it(l)); return x;
    case 0x05: set(Lsu, 1); x.VR(is(l)); x.VR(it(l)); return x;
    case 0x08: case 0x09: set(Ialu, 1); x.dly = true; x.VR(is(l)); x.VW(it(l)); return x;
    case 0x10: case 0x12: case 0x13: set(Ialu, 1); x.VW(1); return x;
    case 0x11: case 0x15: set(Fmac, 4); return x;
    case 0x14: case 0x16: case 0x17: case 0x1C: set(Ialu, 1); x.VW(it(l)); return x;
    case 0x18: case 0x1A: case 0x1B: set(Ialu, 1); x.VR(is(l)); x.VW(it(l)); return x;
    case 0x20: set(Branch, 0); return x;
    case 0x21: set(Branch, 1); x.VW(it(l)); return x;
    case 0x24: set(Branch, 0); x.VR(is(l)); return x;
    case 0x25: set(Branch, 1); x.VR(is(l)); x.VW(it(l)); return x;
    case 0x28: case 0x29: set(Branch, 0); x.VR(is(l)); x.VR(it(l)); return x;
    case 0x2C: case 0x2D: case 0x2E: case 0x2F: set(Branch, 0); x.VR(is(l)); return x;
    case 0x40: break;
    default: x.bad = true; return x;
    }
    const int f = l & 63;
    if (f == 0x30 || f == 0x31 || f == 0x34 || f == 0x35) { set(Ialu, 1); x.dly = true; x.VR(is(l)); x.VR(it(l)); x.VW(id(l)); return x; }
    if (f == 0x32) { set(Ialu, 1); x.dly = true; x.VR(is(l)); x.VW(it(l)); return x; }
    if (f < 0x3C) { x.bad = true; return x; }
    const int fsf = lane(l >> 21 & 3), ftf = lane(l >> 23 & 3);
    switch (special(l))
    {
    case 0x30: set(Fmac, 4); x.R(fs(l), d); x.W(ft(l), d); return x;
    case 0x31: set(Fmac, 4); x.R(fs(l), 15); x.W(ft(l), d); return x;
    case 0x34: case 0x36: set(Lsu, 4); x.viLat = 1; x.dly = true; x.VR(is(l)); x.VW(is(l)); x.W(ft(l), d); return x;
    case 0x35: case 0x37: set(Lsu, 1); x.dly = true; x.VR(it(l)); x.VW(it(l)); x.R(fs(l), d); return x;
    case 0x38: set(Fdiv, 7); x.R(fs(l), fsf); x.R(ft(l), ftf); return x;
    case 0x39: set(Fdiv, 7); x.R(ft(l), ftf); return x;
    case 0x3A: set(Fdiv, 13); x.R(fs(l), fsf); x.R(ft(l), ftf); return x;
    case 0x3B: set(Fdiv, 0); x.waitQ = true; return x;
    case 0x3C: set(Ialu, 1); x.dly = true; x.R(fs(l), fsf); x.VW(it(l)); return x;
    case 0x3D: set(Fmac, 4); x.VR(is(l)); x.W(ft(l), d); return x;
    case 0x3E: set(Lsu, 4); x.VR(is(l)); x.VW(it(l)); return x;
    case 0x3F: set(Lsu, 1); x.VR(is(l)); x.VR(it(l)); return x;
    case 0x40: case 0x41: set(Fmac, 4); x.W(ft(l), d); return x;
    case 0x42: case 0x43: set(Ialu, 1); x.R(fs(l), fsf); return x;
    case 0x64: set(Fmac, 4); x.W(ft(l), d); return x;
    case 0x68: case 0x69: set(Ialu, 1); x.VW(it(l)); return x;
    case 0x6C: set(Kick, 2); x.VR(is(l)); return x;
    case 0x70: set(Efu, 11); x.R(fs(l), 14); return x;
    case 0x71: case 0x72: set(Efu, 18); x.R(fs(l), 14); return x;
    case 0x73: set(Efu, 24); x.R(fs(l), 14); return x;
    case 0x74: set(Efu, 54); x.R(fs(l), 12); return x;
    case 0x75: set(Efu, 54); x.R(fs(l), 10); return x;
    case 0x76: set(Efu, 12); x.R(fs(l), 15); return x;
    case 0x78: case 0x7A: set(Efu, 12); x.R(fs(l), fsf); return x;
    case 0x79: set(Efu, 18); x.R(fs(l), fsf); return x;
    case 0x7B: set(Efu, 0); x.waitP = true; return x;
    case 0x7C: set(Efu, 29); x.R(fs(l), fsf); return x;
    case 0x7D: set(Efu, 54); x.R(fs(l), fsf); return x;
    case 0x7E: set(Efu, 44); x.R(fs(l), fsf); return x;
    }
    x.bad = true;
    return x;
}

// Estado de las tuberias al entrar en un bloque: ciclos que faltan para cada resultado.
struct St
{
    uint8_t vf[32][4]{};
    uint8_t vi[16]{};
    int q = 0, res = 0;
    vector<int> p, mac, clip;
    int bak = 0;
    string key() const
    {
        string k((const char *)vf, sizeof vf);
        k.append((const char *)vi, sizeof vi);
        k += char(q); k += char(res); k += char(bak);
        for (auto *v : {&p, &mac, &clip}) { k += '|'; for (int x : *v) k += char(x); }
        return k;
    }
    void step(int n)
    {
        for (auto &r : vf) for (auto &x : r) x = x > n ? x - n : 0;
        for (auto &x : vi) x = x > n ? x - n : 0;
        q = std::max(0, q - n);
        res = std::max(0, res - n);
        for (auto *v : {&p, &mac, &clip}) for (int &x : *v) x -= n;
    }
};

struct Gen
{
    const Image &im;
    string out;
    std::map<std::pair<uint32_t, string>, int> ids;
    std::map<uint32_t, int> perPc;
    struct Work { uint32_t pc; St s; int id; };
    std::deque<Work> todo;
    std::set<uint32_t> leaders;
    std::map<uint32_t, int> cleanId;
    int tmp = 0, clamped = 0, blocks = 0;
    vector<string> errors;
    bool unsupported = false;
    explicit Gen(const Image &i) : im(i) {}

    uint32_t end() const { return im.base + uint32_t(im.code.size()); }
    bool has(uint32_t pc) const { return pc >= im.head && pc + 8 <= end(); }
    uint32_t lo(uint32_t pc) const { uint32_t v; memcpy(&v, &im.code[pc - im.base], 4); return v; }
    uint32_t up(uint32_t pc) const { uint32_t v; memcpy(&v, &im.code[pc - im.base + 4], 4); return v; }

    int block(uint32_t pc, St s)
    {
        if (perPc[pc] >= 24 && !ids.count({pc, s.key()})) { ++clamped; s = St{}; }
        auto k = std::make_pair(pc, s.key());
        auto f = ids.find(k);
        if (f != ids.end()) return f->second;
        const int n = int(ids.size());
        ids[k] = n;
        ++perPc[pc];
        todo.push_back({pc, s, n});
        return n;
    }

    static string vf(int r) { return r ? F("v%d", r) : string("V0"); }
    static string vi(int r) { return r ? F("i%d", r) : string("0"); }
    static string blend(const string &old, const string &v, int d)
    {
        if (d == 15) return v;
        return F("_mm_blend_ps(%s, %s, %d)", old.c_str(), v.c_str(), (d >> 3 & 1) | (d >> 1 & 2) | (d << 1 & 4) | (d << 3 & 8));
    }
    static const char *cname(int c) { static const char *n[] = {"0x00", "0x55", "0xAA", "0xFF"}; return n[c]; }

    // Resultados con nombre dentro del bloque.
    struct Names { string mac = "mac", q = "q", p = "p", clip = "clip"; string qn; vector<string> pn, mn, cn; };

    static void commit(St &s, Names &n)
    {
        while (!s.mac.empty() && s.mac[0] <= 0) { n.mac = n.mn[0]; s.mac.erase(s.mac.begin()); n.mn.erase(n.mn.begin()); }
        while (!s.clip.empty() && s.clip[0] <= 0) { n.clip = n.cn[0]; s.clip.erase(s.clip.begin()); n.cn.erase(n.cn.begin()); }
        for (size_t i = 0; i < s.p.size();)
        {
            if (s.p[i] <= 0) { n.p = n.pn[i]; s.p.erase(s.p.begin() + i); n.pn.erase(n.pn.begin() + i); } else ++i;
        }
        if (s.q == 0 && !n.qn.empty()) { n.q = n.qn; n.qn.clear(); }
    }

    // Deja los valores pendientes en las variables comunes para el bloque siguiente.
    string settle(const St &s, const Names &n, bool all)
    {
        vector<std::pair<string, string>> mv;
        auto add = [&](const string &t, const string &v) { if (t != v) mv.push_back({t, v}); };
        add("mac", all && !n.mn.empty() ? n.mn.back() : n.mac);
        add("clip", all && !n.cn.empty() ? n.cn.back() : n.clip);
        add("q", all && !n.qn.empty() ? n.qn : n.q);
        add("p", all && !n.pn.empty() ? n.pn.back() : n.p);
        if (!all)
        {
            for (size_t i = 0; i < n.mn.size(); ++i) add(F("mp%d", int(i)), n.mn[i]);
            for (size_t i = 0; i < n.cn.size(); ++i) add(F("cp%d", int(i)), n.cn[i]);
            for (size_t i = 0; i < n.pn.size(); ++i) add(F("pp%d", int(i)), n.pn[i]);
            if (!n.qn.empty()) add("qp", n.qn);
        }
        string a = "    {", b;
        for (size_t i = 0; i < mv.size(); ++i) { a += F(" const auto t%d = %s;", int(i), mv[i].second.c_str()); b += F(" %s = t%d;", mv[i].first.c_str(), int(i)); }
        return mv.empty() ? "" : a + b + " }\n";
    }

    string operandB(const Fm &f, uint32_t u, const Names &n, const string &iv)
    {
        switch (f.b)
        {
        case Fm::Bc: return F("BC<%s>(N(%s))", cname(f.bc), vf(ft(u)).c_str());
        case Fm::Q: return F("_mm_set1_ps(%s)", n.q.c_str());
        case Fm::I: return F("N(_mm_set1_ps(%s))", iv.c_str());
        default: return F("N(%s)", vf(ft(u)).c_str());
        }
    }

    void gen(const Work &w)
    {
        ++blocks;
        St s = w.s;
        Names n;
        for (size_t i = 0; i < s.mac.size(); ++i) n.mn.push_back(F("mp%d", int(i)));
        for (size_t i = 0; i < s.clip.size(); ++i) n.cn.push_back(F("cp%d", int(i)));
        for (size_t i = 0; i < s.p.size(); ++i) n.pn.push_back(F("pp%d", int(i)));
        if (s.q) n.qn = "qp";
        out += F("L%d: // %04x\n{\n", w.id, w.pc);
        uint32_t pc = w.pc;
        int cycles = 0;
        string cond;
        int branch = 0; // 1: en el hueco de retardo, 2: con salto dinamico
        uint32_t target = 0;
        bool ending = false, always = false;
        string endPc;
        for (;;)
        {
            if (!has(pc))
            {
                out += settle(s, n, true) + F("    cyc += %d; pc = 0x%x; goto leave;\n}\n", cycles, pc & 0x3FFF);
                return;
            }
            if (pc != w.pc && leaders.count(pc) && !branch && !ending)
            {
                out += settle(s, n, false) + F("    cyc += %d; goto L%d;\n}\n", cycles, block(pc, s));
                return;
            }
            const uint32_t l = lo(pc), u = up(pc);
            const bool ibit = u >> 31, ebit = u >> 30 & 1;
            const auto jumps = [&](uint32_t at) { return has(at) && !(up(at) >> 31) && lowerUse(lo(at)).pipe == Branch; };
            if ((jumps(pc) || ebit) && jumps(pc + 8) && !branch && !ending)
            {
                out += settle(s, n, true) + F("    cyc += %d; pc = 0x%x; goto leave;\n}\n", cycles, pc); // salto en el hueco de otro
                return;
            }
            const Use uu = upperUse(u), lu = ibit ? Use{} : lowerUse(l);
            if (uu.bad || lu.bad)
            {
                errors.push_back(F("instruccion reservada en %x (%08x %08x)", pc, u, l));
                out += settle(s, n, true) + F("    cyc += %d; pc = 0x%x; goto leave;\n}\n", cycles, pc);
                return;
            }
            // Espera a los operandos.
            int stall = 0;
            for (const Use *x : {&uu, &lu})
            {
                for (int k = 0; k < x->nr; ++k) for (int c = 0; c < 4; ++c) if (x->rd[k].l & lane(c)) stall = std::max<int>(stall, s.vf[x->rd[k].r][c]);
                for (int r = 1; r < 16; ++r) if (x->vir >> r & 1) stall = std::max<int>(stall, s.vi[r]);
            }
            if (lu.pipe == Fdiv) stall = std::max(stall, s.q);
            if (lu.pipe == Efu) stall = std::max(stall, s.res);
            if (lu.waitP) for (int x : s.p) stall = std::max(stall, x);
            s.step(stall);
            cycles += stall;
            commit(s, n);

            const int N = tmp++;
            const int d = dest(u);
            string late; // escrituras al final de la pareja
            string iv = "ireg";
            int uw = 0;
            bool newMac = false, newClip = false;
            const int op = u & 63, sp = op >= 0x3C ? special(u) : -1;
            const bool toAcc = sp >= 0;
            const Fm f = toAcc ? fmAcc(sp) : fmOf(op);
            unsupported = false;
            out += F("    // %04x\n", pc);
            if (f.k == Fm::Max || f.k == Fm::Mini)
            {
                // Comparan los bits tal cual: el juego los usa tambien para copiar enteros (LOI 0x80 + MINI).
                const string b = f.b == Fm::Bc ? F("BC<%s>(%s)", cname(f.bc), vf(ft(u)).c_str()) : f.b == Fm::I ? F("_mm_set1_ps(%s)", iv.c_str()) : vf(ft(u));
                out += F("    const __m128 r%d = %s(%s, %s);\n", N, f.k == Fm::Max ? "vmax" : "vmini", vf(fs(u)).c_str(), b.c_str());
                if (fd(u) && d) { uw = fd(u); late += F("    v%d = %s;\n", uw, blend(vf(uw), F("r%d", N), d).c_str()); }
            }
            else if (f.k != Fm::No)
            {
                const string a = F("a%d", N), b = F("b%d", N), r = F("r%d", N);
                if (f.k == Fm::Opm)
                {
                    out += F("    const __m128 %s = _mm_shuffle_ps(N(%s), N(%s), 0xC9), %s = _mm_shuffle_ps(N(%s), N(%s), 0xD2);\n", a.c_str(), vf(fs(u)).c_str(), vf(fs(u)).c_str(), b.c_str(), vf(ft(u)).c_str(), vf(ft(u)).c_str());
                    out += toAcc ? F("    const __m128 %s = Z3(_mm_mul_ps(%s, %s)); const int m%d = macMul(Z3(%s), %s, %d);\n", r.c_str(), a.c_str(), b.c_str(), N, a.c_str(), b.c_str(), d)
                                 : F("    const __m128 %s = Z3(_mm_sub_ps(acc, _mm_mul_ps(%s, %s))); const int m%d = macMsub(Z3(acc), Z3(%s), %s, %d);\n", r.c_str(), a.c_str(), b.c_str(), N, a.c_str(), b.c_str(), d);
                }
                else
                {
                    out += F("    const __m128 %s = N(%s), %s = %s;\n", a.c_str(), vf(fs(u)).c_str(), b.c_str(), operandB(f, u, n, iv).c_str());
                    const char *A = a.c_str(), *B = b.c_str(), *R = r.c_str();
                    switch (f.k)
                    {
                    case Fm::Add: out += F("    const __m128 %s = _mm_add_ps(%s, %s); const int m%d = macAdd(%s, %s, %d);\n", R, A, B, N, A, B, d); break;
                    case Fm::Sub: out += F("    const __m128 %s = _mm_sub_ps(%s, %s); const int m%d = macSub(%s, %s, %d);\n", R, A, B, N, A, B, d); break;
                    case Fm::Mul: out += F("    const __m128 %s = _mm_mul_ps(%s, %s); const int m%d = macMul(%s, %s, %d);\n", R, A, B, N, A, B, d); break;
                    case Fm::Madd: out += F("    const __m128 %s = _mm_add_ps(acc, _mm_mul_ps(%s, %s)); const int m%d = macMadd(acc, %s, %s, %d);\n", R, A, B, N, A, B, d); break;
                    default: out += F("    const __m128 %s = _mm_sub_ps(acc, _mm_mul_ps(%s, %s)); const int m%d = macMsub(acc, %s, %s, %d);\n", R, A, B, N, A, B, d); break;
                    }
                }
                newMac = d != 0;
                if (toAcc) { if (d) late += F("    acc = %s;\n", blend("acc", r, d).c_str()); }
                else if (fd(u) && d) { uw = fd(u); late += F("    v%d = %s;\n", uw, blend(vf(uw), r, d).c_str()); }
            }
            else if (sp == 0x1F)
            {
                newClip = true;
                out += F("    const int w%d = ((wclip << 6) | clipFlags(%s, %s)) & 0xFFFFFF; wclip = w%d;\n", N, vf(fs(u)).c_str(), vf(ft(u)).c_str(), N);
            }
            else if (sp >= 0x10 && sp <= 0x17)
            {
                static const char *sc[] = {"1.0f", "16.0f", "4096.0f", "32768.0f"};
                out += sp < 0x14 ? F("    const __m128 r%d = _mm_mul_ps(_mm_cvtepi32_ps(_mm_castps_si128(%s)), _mm_set1_ps(1.0f / %s));\n", N, vf(fs(u)).c_str(), sc[sp & 3])
                                 : F("    const __m128 r%d = ftoi(N(%s), %s);\n", N, vf(fs(u)).c_str(), sc[sp & 3]);
                if (ft(u) && d) { uw = ft(u); late += F("    v%d = %s;\n", uw, blend(vf(uw), F("r%d", N), d).c_str()); }
            }
            else if (sp == 0x1D)
            {
                out += F("    const __m128 r%d = _mm_andnot_ps(_mm_set1_ps(-0.0f), %s);\n", N, vf(fs(u)).c_str());
                if (ft(u) && d) { uw = ft(u); late += F("    v%d = %s;\n", uw, blend(vf(uw), F("r%d", N), d).c_str()); }
            }

            // Instruccion inferior.
            string wr;      // vf que escribe
            string newQ, newP;
            int newBak = 0;
            bool isBranch = false;
            auto setVi = [&](int r, const string &e) {
                if (!r) return;
                out += F("    const int n%d = int16_t(%s);\n", N, e.c_str());
                if (lu.dly) { newBak = r; late += F("    bak = i%d;\n", r); }
                late += F("    i%d = n%d;\n", r, N);
            };
            auto setVf = [&](int r, const string &e, int m) {
                if (!r || !m || r == uw) return; // la mitad superior gana
                out += F("    const __m128 l%d = %s;\n", N, e.c_str());
                late += F("    v%d = %s;\n", r, blend(vf(r), F("l%d", N), m).c_str());
            };
            auto bvi = [&](int r) { return r && s.bak == r ? string("int16_t(bak)") : vi(r); };
            if (ibit)
            {
                late += F("    ireg = bitsf(0x%08xu);\n", l);
            }
            else if (!lowerNop(l))
            {
                const int L = dest(l);
                const int comp = L & 8 ? 0 : L & 4 ? 1 : L & 2 ? 2 : 3;
                const string VS = vi(is(l)), VT = vi(it(l));
                const int i12 = int((l >> 21 & 1) << 11 | (l & 0x7FF));
                switch (l >> 25)
                {
                case 0x00: setVf(ft(l), F("ld(D, %s + %d)", VS.c_str(), imm11(l)), L); break;
                case 0x01: out += F("    st<%d>(D, %s + %d, %s);\n", L, VT.c_str(), imm11(l), vf(fs(l)).c_str()); break;
                case 0x04: setVi(it(l), F("ldw(D, %s + %d, %d)", VS.c_str(), imm11(l), comp)); break;
                case 0x05: out += F("    st<%d>(D, %s + %d, _mm_castsi128_ps(_mm_set1_epi32(%s & 0xFFFF)));\n", L, VS.c_str(), imm11(l), VT.c_str()); break;
                case 0x08: setVi(it(l), F("%s + %d", VS.c_str(), imm15u(l))); break;
                case 0x09: setVi(it(l), F("%s - %d", VS.c_str(), imm15u(l))); break;
                case 0x10: setVi(1, F("(%s & 0xFFFFFF) == 0x%x", n.clip.c_str(), l & 0xFFFFFF)); break;
                case 0x11: newClip = true; if (sp == 0x1F) newClip = true; out += F("    const int x%d = 0x%x; wclip = x%d;\n", N, l & 0xFFFFFF, N); break;
                case 0x12: setVi(1, F("(%s & 0x%x) != 0", n.clip.c_str(), l & 0xFFFFFF)); break;
                case 0x13: setVi(1, F("(%s | 0x%x) == 0xFFFFFF", n.clip.c_str(), l & 0xFFFFFF)); break;
                case 0x14: case 0x15: case 0x17: // STATUS completo: que lo haga el interprete
                    unsupported = true; break;
                case 0x16: // FSAND: los cuatro bits actuales salen de MAC; los acumulados no se llevan
                    if (i12 & ~15) unsupported = true;
                    else setVi(it(l), F("statusOf(%s) & %d", n.mac.c_str(), i12));
                    break;
                case 0x18: setVi(it(l), F("(%s & 0xFFFF) == (%s & 0xFFFF)", n.mac.c_str(), VS.c_str())); break;
                case 0x1A: setVi(it(l), F("%s & (%s & 0xFFFF)", n.mac.c_str(), VS.c_str())); break;
                case 0x1B: setVi(it(l), F("%s | (%s & 0xFFFF)", n.mac.c_str(), VS.c_str())); break;
                case 0x1C: setVi(it(l), F("%s & 0xFFF", n.clip.c_str())); break;
                case 0x20: isBranch = true; always = true; target = (pc + 8 + imm11(l) * 8) & 0x3FFF; break;
                case 0x21: isBranch = true; always = true; target = (pc + 8 + imm11(l) * 8) & 0x3FFF; setVi(it(l), F("%d", int((pc + 16) / 8))); break;
                case 0x24: case 0x25:
                    isBranch = true; always = true; target = ~0u;
                    out += F("    const uint32_t j%d = (uint32_t(%s & 0xFFFF) * 8u) & 0x3FFFu;\n", N, vi(is(l)).c_str()); // solo los saltos condicionales ven el VI anterior
                    cond = F("j%d", N);
                    if (l >> 25 == 0x25) setVi(it(l), F("%d", int((pc + 16) / 8)));
                    break;
                case 0x28: case 0x29: case 0x2C: case 0x2D: case 0x2E: case 0x2F:
                {
                    isBranch = true; always = false; target = (pc + 8 + imm11(l) * 8) & 0x3FFF;
                    const string S = bvi(is(l)), T = bvi(it(l));
                    static const char *cmp[] = {"< 0", "> 0", "<= 0", ">= 0"};
                    const int o = l >> 25;
                    out += o < 0x2A ? F("    const bool c%d = %s %s %s;\n", N, S.c_str(), o == 0x28 ? "==" : "!=", T.c_str()) : F("    const bool c%d = %s %s;\n", N, S.c_str(), cmp[o - 0x2C]);
                    cond = F("c%d", N);
                    break;
                }
                case 0x40:
                {
                    const int g = l & 63;
                    if (g == 0x30) { setVi(id(l), VS + " + " + VT); break; }
                    if (g == 0x31) { setVi(id(l), VS + " - " + VT); break; }
                    if (g == 0x32) { setVi(it(l), F("%s + %d", VS.c_str(), int(int32_t((l >> 6 & 31) << 27) >> 27))); break; }
                    if (g == 0x34) { setVi(id(l), VS + " & " + VT); break; }
                    if (g == 0x35) { setVi(id(l), VS + " | " + VT); break; }
                    const string A = vf(fs(l)), B = vf(ft(l));
                    const int fsf = l >> 21 & 3, ftf = l >> 23 & 3;
                    const int z = special(l);
                    switch (z)
                    {
                    case 0x30: setVf(ft(l), A, L); break;
                    case 0x31: setVf(ft(l), F("_mm_shuffle_ps(%s, %s, 0x39)", A.c_str(), A.c_str()), L); break;
                    case 0x34: setVf(ft(l), F("ld(D, %s)", VS.c_str()), L); setVi(is(l), VS + " + 1"); break;
                    case 0x35: out += F("    st<%d>(D, %s, %s);\n", L, VT.c_str(), A.c_str()); setVi(it(l), VT + " + 1"); break;
                    case 0x36: setVf(ft(l), F("ld(D, %s - %d)", VS.c_str(), is(l) ? 1 : 0), L); setVi(is(l), VS + " - 1"); break;
                    case 0x37: out += F("    st<%d>(D, %s - %d, %s);\n", L, VT.c_str(), it(l) ? 1 : 0, A.c_str()); setVi(it(l), VT + " - 1"); break;
                    case 0x38: newQ = F("vdiv(lanef<%d>(N(%s)), lanef<%d>(N(%s)))", fsf, A.c_str(), ftf, B.c_str()); break;
                    case 0x39: newQ = F("vsqrt(lanef<%d>(N(%s)))", ftf, B.c_str()); break;
                    case 0x3A: newQ = F("vrsqrt(lanef<%d>(N(%s)), lanef<%d>(N(%s)))", fsf, A.c_str(), ftf, B.c_str()); break;
                    case 0x3B: case 0x7B: break;
                    case 0x3C: setVi(it(l), F("_mm_extract_epi16(_mm_castps_si128(%s), %d)", A.c_str(), fsf * 2)); break;
                    case 0x3D: setVf(ft(l), F("_mm_castsi128_ps(_mm_set1_epi32(int16_t(%s)))", VS.c_str()), L); break;
                    case 0x3E: setVi(it(l), F("ldw(D, %s, %d)", VS.c_str(), comp)); break;
                    case 0x3F: out += F("    st<%d>(D, %s, _mm_castsi128_ps(_mm_set1_epi32(%s & 0xFFFF)));\n", L, VS.c_str(), VT.c_str()); break;
                    case 0x40: out += "    rreg = rnext(rreg);\n"; // sigue
                    case 0x41: setVf(ft(l), "_mm_castsi128_ps(_mm_set1_epi32(int(rreg)))", L); break;
                    case 0x42: out += F("    rreg = 0x3F800000u | (uint32_t(_mm_extract_epi32(_mm_castps_si128(%s), %d)) & 0x7FFFFFu);\n", A.c_str(), fsf); break;
                    case 0x43: out += F("    rreg = 0x3F800000u | ((rreg ^ uint32_t(_mm_extract_epi32(_mm_castps_si128(%s), %d))) & 0x7FFFFFu);\n", A.c_str(), fsf); break;
                    case 0x64: setVf(ft(l), F("_mm_set1_ps(%s)", n.p.c_str()), L); break;
                    case 0x68: setVi(it(l), "int(S.top & 0x3FFu)"); break;
                    case 0x69: setVi(it(l), "int(S.itop & 0x3FFu)"); break;
                    case 0x6C: out += F("    kick(host, D, uint32_t(%s & 0xFFFF));\n", VS.c_str()); break;
                    default: newP = F("efu<0x%x, %d>(N(%s))", z, fsf, A.c_str()); break;
                    }
                    break;
                }
                }
            }
            if (unsupported) errors.push_back(F("instruccion sin traducir en %x: %08x", pc, l));
            if (!newQ.empty()) { out += F("    const float q%d = %s;\n", N, newQ.c_str()); s.q = lu.lat; n.qn = F("q%d", N); }
            if (!newP.empty()) { out += F("    const float p%d = %s;\n", N, newP.c_str()); s.p.push_back(lu.lat); n.pn.push_back(F("p%d", N)); s.res = lu.lat - 1; }
            if (newMac) { s.mac.push_back(4); n.mn.push_back(F("m%d", N)); }
            if (newClip) { s.clip.push_back(4); n.cn.push_back(!ibit && l >> 25 == 0x11 ? F("x%d", N) : F("w%d", N)); }
            out += late;
            s.bak = newBak;
            if (lu.wr && lu.wr != uw) for (int c = 0; c < 4; ++c) if (lu.wl & lane(c)) s.vf[lu.wr][c] = lu.lat;
            if (uu.wr) for (int c = 0; c < 4; ++c) if (uu.wl & lane(c)) s.vf[uu.wr][c] = 4;
            for (int r = 1; r < 16; ++r) if (lu.viw >> r & 1) s.vi[r] = lu.viLat ? lu.viLat : lu.lat;
            s.step(1);
            ++cycles;
            commit(s, n);

            if (branch || ending)
            {
                if (ending)
                {
                    out += settle(s, n, true) + F("    cyc += %d; pc = %s; goto done;\n}\n", cycles, endPc.empty() ? F("0x%xu", (pc + 8) & 0x3FFF).c_str() : endPc.c_str());
                    return;
                }
                if (branch == 2)
                {
                    out += settle(s, n, true) + F("    cyc += %d; pc = %s; if (cyc > limit) goto toolong; goto dispatch;\n}\n", cycles, cond.c_str());
                    return;
                }
                out += settle(s, n, false) + F("    cyc += %d;\n", cycles);
                auto go = [&](uint32_t t) {
                    if (!has(t)) return F("{ pc = 0x%x; goto outside; }", t);
                    string g = F("goto L%d;", block(t, s));
                    return t <= pc ? F("{ if (cyc > limit) { pc = 0x%x; goto toolong; } %s }", t, g.c_str()) : g;
                };
                if (always) out += "    " + go(target) + "\n}\n";
                else out += F("    if (%s) %s\n    %s\n}\n", cond.c_str(), go(target).c_str(), go(pc + 8).c_str());
                return;
            }
            if (isBranch) branch = target == ~0u ? 2 : 1;
            if (ebit)
            {
                ending = true;
                if (isBranch) endPc = branch == 2 ? cond : always ? F("0x%xu", target) : F("(%s ? 0x%xu : 0x%xu)", cond.c_str(), target, pc + 16);
            }
            pc += 8;
        }
    }

    string run(const string &name)
    {
        // Destinos de salto y puntos de entrada.
        std::set<uint32_t> entry;
        for (uint32_t e : im.entries) if (has(e)) entry.insert(e);
        bool dynamicJumps = false;
        for (uint32_t pc = im.head; pc + 8 <= end(); pc += 8)
            dynamicJumps |= !(up(pc) >> 31) && (lo(pc) >> 25 == 0x24 || lo(pc) >> 25 == 0x25);
        for (uint32_t pc = im.head; pc + 8 <= end(); pc += 8)
        {
            const uint32_t l = lo(pc), u = up(pc);
            if (u >> 30 & 1 && has(pc + 16)) entry.insert(pc + 16); // MSCNT sigue tras el bit E
            if (u >> 31 || upperUse(u).bad) continue;
            const uint32_t o = l >> 25;
            // IADDIU vi, vi0, N: puede ser la direccion de una rutina a la que se llega con JR.
            if (dynamicJumps && o == 0x08 && is(l) == 0 && has(uint32_t(imm15u(l)) * 8)) entry.insert(uint32_t(imm15u(l)) * 8);
            if (o == 0x20 || o == 0x21 || o == 0x28 || o == 0x29 || (o >= 0x2C && o <= 0x2F))
            {
                const uint32_t t = (pc + 8 + imm11(l) * 8) & 0x3FFF;
                if (has(t)) leaders.insert(t);
                if (has(t) && u >> 30 & 1) entry.insert(t); // termina y deja el salto hecho para MSCNT
                // El runtime sigue por su cuenta los saltos sueltos de la tabla inicial.
                if (has(t) && o == 0x20 && u == 0x2FF && has(pc + 8) && lowerNop(lo(pc + 8)) && up(pc + 8) == 0x2FF) entry.insert(t);
            }
            if ((o == 0x21 || o == 0x25) && has(pc + 16)) entry.insert(pc + 16);
        }
        for (uint32_t e : entry) { leaders.insert(e); cleanId[e] = block(e, St{}); }
        while (!todo.empty()) { Work w = todo.front(); todo.pop_front(); gen(w); }
        string h = F("static int %s(VU1State &S, uint8_t *D, void *host, uint64_t limit)\n{\n", name.c_str());
        for (int r = 1; r < 32; ++r) h += F("    __m128 v%d = _mm_loadu_ps(S.vf[%d]);\n", r, r);
        for (int r = 1; r < 16; ++r) h += F("    int i%d = S.vi[%d];\n", r, r);
        h += "    __m128 acc = _mm_loadu_ps(S.acc);\n    float q = S.q, p = S.p, ireg = S.i, qp = 0, pp0 = 0, pp1 = 0;\n    uint32_t rreg = S.r, pc = S.pc;\n"
             "    int mac = int(S.mac), clip = int(S.clip), wclip = clip, bak = 0, mp0 = 0, mp1 = 0, mp2 = 0, mp3 = 0, cp0 = 0, cp1 = 0, cp2 = 0, cp3 = 0;\n"
             "    uint64_t cyc = 0;\n    int code = 0;\n    (void)bak; (void)qp; (void)pp0; (void)pp1; (void)mp0; (void)mp1; (void)mp2; (void)mp3; (void)cp0; (void)cp1; (void)cp2; (void)cp3; (void)limit; (void)host;\n"
             "    const __m128 V0 = _mm_set_ps(1.0f, 0.0f, 0.0f, 0.0f);\ndispatch:\n    switch (pc)\n    {\n";
        for (auto &c : cleanId) h += F("    case 0x%x: goto L%d;\n", c.first, c.second);
        h += "    default: goto outside;\n    }\n";
        string t = "leave:\noutside:\n    code = 1;\n    goto done;\ntoolong:\n    code = 2;\ndone:\n";
        for (int r = 1; r < 32; ++r) t += F("    _mm_storeu_ps(S.vf[%d], v%d);\n", r, r);
        for (int r = 1; r < 16; ++r) t += F("    S.vi[%d] = i%d;\n", r, r);
        t += "    _mm_storeu_ps(S.acc, acc);\n    S.q = q; S.p = p; S.i = ireg; S.r = rreg; S.pc = pc; S.mac = uint32_t(mac); S.clip = uint32_t(clip); S.cycles += cyc;\n    return code;\n}\n";
        return h + out + t;
    }
};

int main(int argc, char **argv)
{
    if (argc < 3) return fprintf(stderr, "uso: vu1recomp <ELF> <salida> [desde]\n"), 1;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return perror(argv[1]), 1;
    vector<uint8_t> e;
    fseek(f, 0, SEEK_END);
    e.resize(ftell(f));
    fseek(f, 0, SEEK_SET);
    if (fread(e.data(), 1, e.size(), f) != e.size()) return 1;
    fclose(f);
    const uint32_t from = argc > 3 ? strtoul(argv[3], nullptr, 0) : 0;
    std::set<uint32_t> vu0Images;
    std::set<uint32_t> extraEntries; // +0xNNN: rutina a la que el juego llega con un JR cuyo destino viene en los datos
    vector<Image> loose;
    for (int k = 4; k < argc; ++k)
        if (!strncmp(argv[k], "vu0:", 4) || !strncmp(argv[k], "vu1:", 4))
        {
            Image im;
            char *at = argv[k] + 4;
            im.fileOffset = strtoul(at, &at, 0);
            if (*at) im.base = strtoul(at + 1, &at, 0);
            const uint32_t size = *at ? strtoul(at + 1, &at, 0) : 0;
            while (*at) im.entries.insert(strtoul(at + 1, &at, 0));
            if (!size || im.fileOffset + size > e.size()) return fprintf(stderr, "programa suelto mal escrito: %s\n", argv[k]), 1;
            im.code.assign(e.begin() + im.fileOffset, e.begin() + im.fileOffset + size);
            im.entries.insert(im.base);
            loose.push_back(im);
            if (argv[k][2] == '0') vu0Images.insert(im.fileOffset);
        }
        else if (argv[k][0] == '+') extraEntries.insert(strtoul(argv[k] + 1, nullptr, 0));
        else vu0Images.insert(strtoul(argv[k], nullptr, 0));
    struct Mpg { uint32_t off, addr, num; };
    vector<Mpg> m;
    for (uint32_t i = from; i + 8 < e.size(); i += 4)
    {
        if (e[i + 3] != 0x4A || (i & 7) != 4) continue;
        const uint32_t num = e[i + 2] ? e[i + 2] : 256, addr = e[i] + 256u * e[i + 1];
        if (addr + num > 2048 || i + 4 + num * 8 > e.size()) continue;
        bool ok = true; // solo cuentan los que son microcodigo valido
        for (uint32_t k = 0; k < num && ok; ++k)
        {
            uint32_t l, u;
            memcpy(&l, &e[i + 4 + k * 8], 4);
            memcpy(&u, &e[i + 8 + k * 8], 4);
            ok = !upperUse(u).bad && (u >> 31 || !lowerUse(l).bad);
        }
        if (!ok) { fprintf(stderr, "descartado MPG en %x\n", i); continue; }
        m.push_back({i, addr * 8, num});
        i += num * 8;
    }
    vector<Image> images;
    std::set<uint32_t> headTargets;
    for (size_t i = 0; i < m.size(); ++i)
    {
        const uint8_t *c = &e[m[i].off + 4];
        if (m[i].num <= 12 && !images.empty())
        {
            Image &im = images.back(); // cabecera que cambia los puntos de entrada de la imagen anterior
            im.head = std::max(im.head, m[i].addr + m[i].num * 8);
            for (uint32_t k = 0; k < m[i].num; ++k)
            {
                uint32_t l;
                memcpy(&l, c + k * 8, 4);
                if (l >> 25 == 0x20) im.entries.insert((m[i].addr + k * 8 + 8 + imm11(l) * 8) & 0x3FFF);
            }
            continue;
        }
        if (!images.empty() && m[i].addr == images.back().base + images.back().code.size() && m[i].addr != 0)
        {
            images.back().code.insert(images.back().code.end(), c, c + m[i].num * 8);
            continue;
        }
        Image im;
        im.base = m[i].addr;
        im.fileOffset = m[i].off;
        im.code.assign(c, c + m[i].num * 8);
        images.push_back(im);
    }
    const size_t packed = images.size();
    images.insert(images.end(), loose.begin(), loose.end());
    const string dir = argv[2];
    string table, decl;
    int total = 0;
    for (size_t k = 0; k < images.size(); ++k)
    {
        Image &im = images[k];
        for (uint32_t pc = im.base; pc < im.base + 0x100 && pc + 8 <= im.base + im.code.size(); pc += 8)
        {
            uint32_t l;
            memcpy(&l, &im.code[pc - im.base], 4);
            if (pc < im.head && l >> 25 == 0x20) im.entries.insert((pc + 8 + imm11(l) * 8) & 0x3FFF);
            if (pc >= im.head && pc < 0x60) im.entries.insert(pc);
        }
        if (k < packed) im.entries.insert(extraEntries.begin(), extraEntries.end());
        im.head = std::max(im.head, im.base);
        Gen g(im);
        const bool vu0 = vu0Images.count(im.fileOffset) != 0;
        const string body = g.run(F("run%d", int(k)));
        FILE *o = fopen(F("%s/vu1_%02d.cpp", dir.c_str(), int(k)).c_str(), "wb");
        if (!o) return perror("salida"), 1;
        fprintf(o, "// Generado por vu1recomp a partir del ejecutable del juego: no publicar.\n%s#include \"runtime/ps2_vu1_native.h\"\nusing namespace vu1native;\n\n%s\nstatic const uint8_t code[] = {", vu0 ? "#define PS2_VU_DATA_MASK 0xFF0u\n" : "", body.c_str());
        for (uint32_t i = im.head - im.base; i < im.code.size(); ++i) fprintf(o, "%s%u,", i % 32 ? "" : "\n", im.code[i]);
        fprintf(o, "\n};\nextern const VU1NativeProgram vu1Program%d;\nconst VU1NativeProgram vu1Program%d = {0x%xu, 0x%xu, sizeof code, code, run%d, \"%05x\"};\n", int(k), int(k), vu0 ? 0x1000 : 0x4000, im.head, int(k), im.fileOffset);
        fclose(o);
        decl += F("extern const VU1NativeProgram vu1Program%d;\n", int(k));
        table += F("vu1Program%d, ", int(k));
        const int pairs = int(im.code.size() / 8);
        total += pairs;
        printf("%2d  fichero %06x  dir %04x-%04x  cabecera %03x  parejas %4d  bloques %4d  recortes %d  codigo %zu KB%s\n", int(k), im.fileOffset, im.base, im.base + int(im.code.size()), im.head, pairs, g.blocks, g.clamped, body.size() / 1024, vu0 ? "  VU0" : "");
        std::set<string> seen(g.errors.begin(), g.errors.end());
        int shown = 0;
        for (auto &x : seen) if (shown++ < 6) printf("      aviso: %s\n", x.c_str());
    }
    FILE *o = fopen((dir + "/vu1_table.cpp").c_str(), "wb");
    fprintf(o, "// Generado por vu1recomp.\n#include \"runtime/ps2_vu1_native.h\"\n%sstatic const bool registered = [] {\n    static const VU1NativeProgram all[] = {%s};\n    registerVU1NativePrograms(all, sizeof all / sizeof *all);\n    return true;\n}();\n", decl.c_str(), table.c_str());
    fclose(o);
    printf("%zu imagenes, %d parejas\n", images.size(), total);
}