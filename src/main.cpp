// ============================================================================
//  xi.cpp — LE programme Xi, tout-en-un (module assembleur x86-64)
//  ---------------------------------------------------------------------------
//  Ce fichier unique contient TOUT : le lexer (coloration), l'assembleur,
//  la machine virtuelle x86-64 avec syscalls Linux, l'éditeur à la palette
//  Xi, la console d'exécution, la touche VAR et la boîte à outils.
//
//  Sur PC (pour tester la logique) :
//      g++ -DXI_PC_TEST -std=c++17 -O2 -o xi_pc xi.cpp && ./xi_pc
//
//  Sur calculatrice : coller ce fichier comme src/main.cpp du modèle
//  officiel d'app externe (epsilon-sample-app-cpp) ; le Makefile du modèle
//  produit alors un .nwa installable via l'uploader NumWorks.
//  Fusionné automatiquement depuis les modules testés du projet Xi.
// ============================================================================

// ═══════════════════════ [asm_lexer.hpp] ═══════════════════════
// ============================================================================
//  Xi — firmware NumWorks — Lexer assembleur x86-64 (syntaxe NASM/Intel)
//  ---------------------------------------------------------------------------
//  Une seule source de vérité pour deux usages : la coloration syntaxique de
//  l'éditeur et l'alimentation de l'assembleur/VM. C++17, zéro dépendance.
//
//  Palette Xi : Keyword (mnémoniques + directives) -> rouge
//               String -> bleu foncé | Number -> bleu clair
//               Register -> classe dédiée (noir par défaut, au choix du
//               firmware) | Comment -> gris | Default (étiquettes...) -> noir
// ============================================================================

#include <algorithm>
#include <cctype>
#include <string>
#include <unordered_map>
#include <vector>

namespace xi {

enum class AsmClass { Default, Keyword, Register, String, Number, Comment };

struct AsmToken {
  AsmClass cls;
  std::string text;  // texte source exact
  std::string up;    // MAJUSCULES pour les mots, vide sinon
  int line = 1;
  int col = 1;
};

// Mnémoniques et directives du « x86-64-Xi niveau 1 » (table triée).
inline const std::vector<std::string>& asmKeywordTable() {
  static const std::vector<std::string> k = {
      ".BSS", ".DATA", ".TEXT", "ADD",  "AND",  "BITS", "CALL", "CMP",  "DB",
      "DEC",  "DQ",    "GLOBAL", "IMUL", "INC",  "JE",   "JG",   "JGE",
      "JL",   "JLE",   "JMP",   "JNE",  "JNZ",  "JZ",   "LEA",  "MOV",
      "NEG",  "NOP",   "NOT",   "OR",   "POP",  "PUSH", "RET",  "SECTION",
      "SHL",  "SHR",   "SUB",   "SYSCALL", "XOR",
  };
  return k;
}

inline bool isAsmKeyword(const std::string& up) {
  const auto& t = asmKeywordTable();
  return std::binary_search(t.begin(), t.end(), up);
}

// Registres 64 bits, identifiants canoniques 0..15.
inline int asmRegId(const std::string& up) {
  static const std::unordered_map<std::string, int> m = {
      {"RAX", 0}, {"RBX", 1}, {"RCX", 2},  {"RDX", 3},
      {"RSI", 4}, {"RDI", 5}, {"RBP", 6},  {"RSP", 7},
      {"R8", 8},  {"R9", 9},  {"R10", 10}, {"R11", 11},
      {"R12", 12}, {"R13", 13}, {"R14", 14}, {"R15", 15},
  };
  auto it = m.find(up);
  return it == m.end() ? -1 : it->second;
}

inline const char* asmRegName(int id) {
  static const char* n[16] = {"rax", "rbx", "rcx", "rdx", "rsi", "rdi",
                              "rbp", "rsp", "r8",  "r9",  "r10", "r11",
                              "r12", "r13", "r14", "r15"};
  return (id >= 0 && id < 16) ? n[id] : "?";
}

class AsmLexer {
 public:
  explicit AsmLexer(const std::string& src) : s_(src) {}

  std::vector<AsmToken> tokenize() {
    std::vector<AsmToken> out;
    while (true) {
      skipSpaces();
      if (eof()) break;
      const int line = line_, col = col_;
      const char c = peek();

      // Commentaire : ; jusqu'à la fin de la ligne
      if (c == ';') {
        std::string txt;
        while (!eof() && peek() != '\n') txt += get();
        out.push_back({AsmClass::Comment, txt, "", line, col});
        continue;
      }
      // Chaîne : "..." ou '...'
      if (c == '"' || c == '\'') {
        const char q = get();
        std::string txt(1, q);
        while (!eof() && peek() != q && peek() != '\n') txt += get();
        if (!eof() && peek() == q) txt += get();
        out.push_back({AsmClass::String, txt, "", line, col});
        continue;
      }
      // Nombre : décimal ou hexadécimal 0x...
      if (std::isdigit(static_cast<unsigned char>(c))) {
        std::string txt;
        txt += get();
        if ((peek() == 'x' || peek() == 'X') && txt == "0") {
          txt += get();
          while (!eof() && std::isxdigit(static_cast<unsigned char>(peek())))
            txt += get();
        } else {
          while (!eof() && std::isdigit(static_cast<unsigned char>(peek())))
            txt += get();
        }
        out.push_back({AsmClass::Number, txt, "", line, col});
        continue;
      }
      // Mot : mnémonique, directive, registre ou étiquette.
      // Caractères admis : lettres, chiffres, _ et . (directives .data...)
      if (std::isalpha(static_cast<unsigned char>(c)) || c == '_' ||
          c == '.') {
        std::string txt;
        while (!eof() && isWordChar(peek())) txt += get();
        const std::string up = upper(txt);
        AsmClass cls = AsmClass::Default;
        if (isAsmKeyword(up)) cls = AsmClass::Keyword;
        else if (asmRegId(up) >= 0) cls = AsmClass::Register;
        out.push_back({cls, txt, up, line, col});
        continue;
      }
      // Ponctuation : , : [ ] + - *
      std::string txt(1, get());
      out.push_back({AsmClass::Default, txt, "", line, col});
    }
    return out;
  }

 private:
  const std::string& s_;
  size_t i_ = 0;
  int line_ = 1, col_ = 1;

  bool eof() const { return i_ >= s_.size(); }
  char peek(size_t k = 0) const {
    return (i_ + k < s_.size()) ? s_[i_ + k] : '\0';
  }
  char get() {
    char c = s_[i_++];
    if (c == '\n') { line_++; col_ = 1; } else { col_++; }
    return c;
  }
  void skipSpaces() {
    while (!eof()) {
      char c = peek();
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') get();
      else break;
    }
  }
  static bool isWordChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.';
  }
  static std::string upper(std::string t) {
    for (char& c : t)
      c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return t;
  }
};

}  // namespace xi

// ═══════════════════════ [x64_vm.hpp] ═══════════════════════
// ============================================================================
//  Xi — firmware NumWorks — Mini-machine x86-64 + couche Linux émulée
//  ---------------------------------------------------------------------------
//  Deux étages :
//    1. Assembleur deux passes (syntaxe NASM) : résout les étiquettes avant et
//       arrière, installe .data en mémoire, produit une représentation interne
//       (une instruction décodée par ligne — pas d'octets machine réels : la
//       pédagogie y gagne des messages d'erreur clairs, ligne par ligne).
//    2. VM : 16 registres 64 bits, 64 Kio de RAM émulée, pile descendante,
//       drapeaux ZF/SF, et syscalls Linux : 0=read, 1=write, 60=exit.
//  E/S injectables (la console du firmware branchera les siennes) et step()
//  unitaire : l'exécution pas à pas est native.
// ============================================================================

#include <cstdint>
#include <functional>
#include <csetjmp>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>


namespace xi {

// Système d'erreurs SANS exceptions C++ (le moule embarqué les interdit) :
// xiFail() enregistre le message puis saute au point de reprise posé par
// setjmp() dans runProgram — la technique classique de l'embarqué.
struct AsmError {
  char msg[96] = {0};
  int line = 0;
};
inline AsmError& xiLastError() { static AsmError e; return e; }
inline std::jmp_buf& xiRecovery() { static std::jmp_buf b; return b; }
[[noreturn]] inline void xiFail(const std::string& message, int line) {
  AsmError& e = xiLastError();
  std::size_t n = message.size() < sizeof(e.msg) - 1 ? message.size()
                                                     : sizeof(e.msg) - 1;
  std::memcpy(e.msg, message.data(), n);
  e.msg[n] = '\0';
  e.line = line;
  std::longjmp(xiRecovery(), 1);
}

enum class Op {
  Mov, Lea, Add, Sub, Imul, And, Or, Xor, Shl, Shr, Cmp, Inc, Dec, Neg, Not,
  Push, Pop, Jmp, Je, Jne, Jl, Jle, Jg, Jge, Call, Ret, Syscall, Nop
};

struct Operand {
  enum Kind { None, Reg, Imm, MemAddr, MemReg, Label } kind = None;
  int reg = -1;            // Reg / MemReg
  long long imm = 0;       // Imm (ou adresse/index résolus)
  std::string label;       // Label en attente de résolution
  int line = 1;
};

struct Instr {
  Op op = Op::Nop;
  std::string mn;          // mnémonique source (trace, erreurs)
  Operand a, b;
  int line = 1;
};

// ------------------------------------------------------------ Assembleur ---
class Assembler {
 public:
  struct Program {
    std::vector<Instr> text;
    std::vector<uint8_t> data;       // image .data, chargée à DATA_BASE
    size_t entry = 0;                // index de _start (ou 0)
  };
  static constexpr unsigned DATA_BASE = 0x1000;

  static Program assemble(const std::vector<AsmToken>& raw) {
    // On retire les commentaires et on regroupe par ligne source.
    std::vector<std::vector<AsmToken>> lines;
    for (const auto& t : raw) {
      if (t.cls == AsmClass::Comment) continue;
      if (lines.empty() || lines.back().front().line != t.line)
        lines.push_back({});
      lines.back().push_back(t);
    }
    Program p;
    std::unordered_map<std::string, size_t> textLabels;
    std::unordered_map<std::string, unsigned> dataLabels;

    // ---- Passe 1 : étiquettes, image .data ------------------------------
    {
      char section = 'T';  // T=texte, D=data
      size_t instrCount = 0;
      for (auto& ln : lines) {
        size_t i = skipLabels(ln, 0, [&](const std::string& name, int line) {
          if (section == 'T') {
            if (textLabels.count(name))
              xiFail("étiquette dupliquée : " + name, line);
            textLabels[name] = instrCount;
          } else {
            if (dataLabels.count(name))
              xiFail("étiquette dupliquée : " + name, line);
            dataLabels[name] = DATA_BASE + (unsigned)p.data.size();
          }
        });
        // Étiquette de donnée sans deux-points (style NASM : nom db ...)
        if (i + 1 < ln.size() && ln[i].cls == AsmClass::Default &&
            !ln[i].up.empty() &&
            (ln[i + 1].up == "DB" || ln[i + 1].up == "DQ")) {
          if (section != 'D')
            xiFail("données hors de section .data", ln[i].line);
          if (dataLabels.count(ln[i].up))
            xiFail("étiquette dupliquée : " + ln[i].text, ln[i].line);
          dataLabels[ln[i].up] = DATA_BASE + (unsigned)p.data.size();
          i++;
        }
        if (i >= ln.size()) continue;
        const AsmToken& t0 = ln[i];
        if (t0.up == "SECTION") { section = sectionOf(ln, i); continue; }
        if (t0.up == "GLOBAL" || t0.up == "BITS") continue;
        if (t0.up == "DB" || t0.up == "DQ") {
          if (section != 'D')
            xiFail(t0.text + " hors de section .data", t0.line);
          layoutData(p.data, ln, i);
          continue;
        }
        if (t0.cls == AsmClass::Keyword) { instrCount++; continue; }
        xiFail("instruction ou directive attendue : " + t0.text,
                       t0.line);
      }
    }
    // ---- Passe 2 : encodage --------------------------------------------
    {
      char section = 'T';
      for (auto& ln : lines) {
        size_t i = skipLabels(ln, 0, [](const std::string&, int) {});
        if (i + 1 < ln.size() && ln[i].cls == AsmClass::Default &&
            !ln[i].up.empty() &&
            (ln[i + 1].up == "DB" || ln[i + 1].up == "DQ"))
          i++;
        if (i >= ln.size()) continue;
        const AsmToken& t0 = ln[i];
        if (t0.up == "SECTION") { section = sectionOf(ln, i); continue; }
        if (t0.up == "GLOBAL" || t0.up == "BITS" || t0.up == "DB" ||
            t0.up == "DQ") continue;
        if (section != 'T')
          xiFail("instruction hors de section .text", t0.line);
        p.text.push_back(encode(ln, i, textLabels, dataLabels));
      }
    }
    auto it = textLabels.find("_START");
    p.entry = (it != textLabels.end()) ? it->second : 0;
    return p;
  }

 private:
  template <typename F>
  static size_t skipLabels(const std::vector<AsmToken>& ln, size_t i, F def) {
    while (i + 1 < ln.size() && ln[i].cls == AsmClass::Default &&
           !ln[i].up.empty() && ln[i + 1].text == ":") {
      def(ln[i].up, ln[i].line);
      i += 2;
    }
    return i;
  }

  static char sectionOf(const std::vector<AsmToken>& ln, size_t i) {
    if (i + 1 >= ln.size())
      xiFail("nom de section attendu (.data, .text)", ln[i].line);
    const std::string& s = ln[i + 1].up;
    if (s == ".DATA" || s == ".BSS") return 'D';
    if (s == ".TEXT") return 'T';
    xiFail("section inconnue : " + ln[i + 1].text, ln[i + 1].line);
  }

  static void layoutData(std::vector<uint8_t>& img,
                         const std::vector<AsmToken>& ln, size_t i) {
    const bool wide = (ln[i].up == "DQ");
    i++;
    bool expectValue = true;
    while (i < ln.size()) {
      const AsmToken& t = ln[i];
      if (t.text == "," && t.up.empty()) { i++; expectValue = true; continue; }
      if (!expectValue)
        xiFail("virgule attendue dans " + std::string(wide ? "dq" : "db"),
                       t.line);
      if (t.cls == AsmClass::String) {
        if (wide) xiFail("chaîne interdite dans dq", t.line);
        const std::string v = stripQuotes(t.text);
        for (char c : v) img.push_back((uint8_t)c);
      } else if (t.cls == AsmClass::Number) {
        long long v = parseNumber(t);
        if (wide) {
          for (int k = 0; k < 8; ++k) img.push_back((uint8_t)(v >> (8 * k)));
        } else {
          if (v < 0 || v > 255)
            xiFail("db attend des octets (0-255)", t.line);
          img.push_back((uint8_t)v);
        }
      } else {
        xiFail("valeur invalide dans les données : " + t.text, t.line);
      }
      expectValue = false;
      i++;
    }
  }

  static long long parseNumber(const AsmToken& t) {
    const std::string& x = t.text;
    char* end = nullptr;
    long long v = 0;
    if (x.size() > 2 && (x[1] == 'x' || x[1] == 'X')) {
      v = (long long)std::strtoull(x.c_str() + 2, &end, 16);
      if (end == x.c_str() + 2 || *end != '\0')
        xiFail("nombre invalide : " + x, t.line);
    } else {
      v = std::strtoll(x.c_str(), &end, 10);
      if (end == x.c_str() || *end != '\0')
        xiFail("nombre invalide : " + x, t.line);
    }
    return v;
  }

  static std::string stripQuotes(const std::string& s) {
    if (s.size() >= 2 && (s.front() == '"' || s.front() == '\'') &&
        s.back() == s.front())
      return s.substr(1, s.size() - 2);
    return s;
  }

  struct Spec { Op op; int arity; bool jump; };
  static const Spec* specOf(const std::string& up) {
    static const std::unordered_map<std::string, Spec> m = {
        {"MOV", {Op::Mov, 2, false}},  {"LEA", {Op::Lea, 2, false}},
        {"ADD", {Op::Add, 2, false}},  {"SUB", {Op::Sub, 2, false}},
        {"IMUL", {Op::Imul, 2, false}},{"AND", {Op::And, 2, false}},
        {"OR", {Op::Or, 2, false}},    {"XOR", {Op::Xor, 2, false}},
        {"SHL", {Op::Shl, 2, false}},  {"SHR", {Op::Shr, 2, false}},
        {"CMP", {Op::Cmp, 2, false}},  {"INC", {Op::Inc, 1, false}},
        {"DEC", {Op::Dec, 1, false}},  {"NEG", {Op::Neg, 1, false}},
        {"NOT", {Op::Not, 1, false}},  {"PUSH", {Op::Push, 1, false}},
        {"POP", {Op::Pop, 1, false}},  {"JMP", {Op::Jmp, 1, true}},
        {"JE", {Op::Je, 1, true}},     {"JZ", {Op::Je, 1, true}},
        {"JNE", {Op::Jne, 1, true}},   {"JNZ", {Op::Jne, 1, true}},
        {"JL", {Op::Jl, 1, true}},     {"JLE", {Op::Jle, 1, true}},
        {"JG", {Op::Jg, 1, true}},     {"JGE", {Op::Jge, 1, true}},
        {"CALL", {Op::Call, 1, true}}, {"RET", {Op::Ret, 0, false}},
        {"SYSCALL", {Op::Syscall, 0, false}},
        {"NOP", {Op::Nop, 0, false}},
    };
    auto it = m.find(up);
    return it == m.end() ? nullptr : &it->second;
  }

  static Instr encode(const std::vector<AsmToken>& ln, size_t i,
                      const std::unordered_map<std::string, size_t>& textL,
                      const std::unordered_map<std::string, unsigned>& dataL) {
    const AsmToken& t0 = ln[i];
    const Spec* sp = specOf(t0.up);
    if (!sp)
      xiFail("mnémonique hors du niveau 1 : " + t0.text, t0.line);
    Instr ins;
    ins.op = sp->op;
    ins.mn = t0.text;
    ins.line = t0.line;
    i++;
    if (sp->arity >= 1) {
      ins.a = parseOperand(ln, i, t0.line);
      if (sp->arity == 2) {
        if (i < ln.size() && ln[i].text == ",") i++;
        else xiFail("virgule attendue après le 1er opérande", t0.line);
        ins.b = parseOperand(ln, i, t0.line);
      }
    }
    if (i < ln.size())
      xiFail("trop d'opérandes pour " + t0.text, ln[i].line);
    resolve(ins.a, sp->jump, textL, dataL);
    resolve(ins.b, false, textL, dataL);
    check(ins);
    return ins;
  }

  static Operand parseOperand(const std::vector<AsmToken>& ln, size_t& i,
                              int line) {
    if (i >= ln.size()) xiFail("opérande attendu", line);
    Operand o;
    const AsmToken& t = ln[i];
    o.line = t.line;
    if (t.text == "[" && t.up.empty()) {  // [reg] ou [étiquette]
      i++;
      if (i >= ln.size()) xiFail("'[' non fermé", line);
      const AsmToken& in = ln[i];
      if (in.cls == AsmClass::Register) { o.kind = Operand::MemReg; o.reg = asmRegId(in.up); }
      else if (in.cls == AsmClass::Default && !in.up.empty()) { o.kind = Operand::MemAddr; o.label = in.up; }
      else xiFail("registre ou étiquette attendu entre [ ]", in.line);
      i++;
      if (i >= ln.size() || ln[i].text != "]")
        xiFail("']' attendu", in.line);
      i++;
      return o;
    }
    if (t.cls == AsmClass::Register) { o.kind = Operand::Reg; o.reg = asmRegId(t.up); i++; return o; }
    if (t.text == "-" && t.up.empty()) {
      i++;
      if (i >= ln.size() || ln[i].cls != AsmClass::Number)
        xiFail("nombre attendu après -", t.line);
      o.kind = Operand::Imm; o.imm = -parseNumber(ln[i]); i++; return o;
    }
    if (t.cls == AsmClass::Number) { o.kind = Operand::Imm; o.imm = parseNumber(t); i++; return o; }
    if (t.cls == AsmClass::Default && !t.up.empty()) { o.kind = Operand::Label; o.label = t.up; i++; return o; }
    xiFail("opérande invalide : " + t.text, t.line);
  }

  static void resolve(Operand& o, bool jumpTarget,
                      const std::unordered_map<std::string, size_t>& textL,
                      const std::unordered_map<std::string, unsigned>& dataL) {
    if (o.kind == Operand::Label) {
      if (jumpTarget) {
        auto it = textL.find(o.label);
        if (it == textL.end())
          xiFail("étiquette de saut inconnue : " + o.label, o.line);
        o.kind = Operand::Imm; o.imm = (long long)it->second;
      } else {
        auto it = dataL.find(o.label);
        if (it == dataL.end())
          xiFail("étiquette de donnée inconnue : " + o.label, o.line);
        o.kind = Operand::Imm; o.imm = (long long)it->second;
      }
    } else if (o.kind == Operand::MemAddr) {
      auto it = dataL.find(o.label);
      if (it == dataL.end())
        xiFail("étiquette de donnée inconnue : " + o.label, o.line);
      o.imm = (long long)it->second;
    }
  }

  static void check(const Instr& ins) {
    auto isMem = [](const Operand& o) {
      return o.kind == Operand::MemAddr || o.kind == Operand::MemReg;
    };
    if (isMem(ins.a) && isMem(ins.b))
      xiFail("mémoire vers mémoire interdit (passe par un registre)",
                     ins.line);
    switch (ins.op) {
      case Op::Lea:
        if (ins.a.kind != Operand::Reg || ins.b.kind != Operand::MemAddr)
          xiFail("lea attend : lea registre, [étiquette]", ins.line);
        break;
      case Op::Pop: case Op::Inc: case Op::Dec: case Op::Neg: case Op::Not:
        if (ins.a.kind != Operand::Reg)
          xiFail(ins.mn + " attend un registre", ins.line);
        break;
      case Op::Add: case Op::Sub: case Op::Imul: case Op::And: case Op::Or:
      case Op::Xor: case Op::Shl: case Op::Shr: case Op::Mov: case Op::Cmp:
        if (ins.a.kind == Operand::Imm)
          xiFail("la destination de " + ins.mn +
                         " ne peut pas être un immédiat", ins.line);
        break;
      default: break;
    }
  }
};

// -------------------------------------------------------------------- VM ---
class X64VM {
 public:
  using Writer = std::function<void(const std::string&)>;
  using Reader = std::function<std::string()>;

  X64VM(Assembler::Program prog, Writer w, Reader r)
      : p_(std::move(prog)), write_(std::move(w)), read_(std::move(r)),
        ram_(RAM_SIZE, 0) {
    for (size_t k = 0; k < p_.data.size(); ++k) {
      if (Assembler::DATA_BASE + k >= RAM_SIZE)
        xiFail("section .data trop grande", 1);
      ram_[Assembler::DATA_BASE + k] = p_.data[k];
    }
    reg_[7] = RAM_SIZE;  // rsp au sommet, pile descendante
    rip_ = p_.entry;
  }

  bool halted() const { return halted_; }
  long long exitCode() const { return exitCode_; }
  bool exitedCleanly() const { return cleanExit_; }
  size_t rip() const { return rip_; }
  uint64_t reg(int i) const { return reg_[i]; }
  bool zf() const { return zf_; }
  bool sf() const { return sf_; }
  const Instr* lastInstr() const { return last_; }

  // Exécute UNE instruction. Renvoie faux quand la machine est arrêtée.
  bool step() {
    if (halted_) return false;
    if (rip_ >= p_.text.size()) {  // tombé au bout du .text sans exit
      halted_ = true;
      cleanExit_ = false;
      return false;
    }
    if (++steps_ > MAX_STEPS)
      xiFail("trop d'instructions exécutées (boucle infinie ?)",
                     p_.text[rip_].line);
    const Instr& I = p_.text[rip_];
    last_ = &I;
    size_t next = rip_ + 1;
    switch (I.op) {
      case Op::Nop: break;
      case Op::Mov: store(I.a, load(I.b)); break;
      case Op::Lea: reg_[I.a.reg] = (uint64_t)I.b.imm; break;
      case Op::Add: alu(I, load(I.a) + load(I.b)); break;
      case Op::Sub: alu(I, load(I.a) - load(I.b)); break;
      case Op::Imul:
        alu(I, (uint64_t)((int64_t)load(I.a) * (int64_t)load(I.b)));
        break;
      case Op::And: alu(I, load(I.a) & load(I.b)); break;
      case Op::Or:  alu(I, load(I.a) | load(I.b)); break;
      case Op::Xor: alu(I, load(I.a) ^ load(I.b)); break;
      case Op::Shl: alu(I, load(I.a) << (load(I.b) & 63)); break;
      case Op::Shr: alu(I, load(I.a) >> (load(I.b) & 63)); break;
      case Op::Cmp: setFlags(load(I.a) - load(I.b)); break;
      case Op::Inc: alu1(I, load(I.a) + 1); break;
      case Op::Dec: alu1(I, load(I.a) - 1); break;
      case Op::Neg: alu1(I, (uint64_t)(-(int64_t)load(I.a))); break;
      case Op::Not: store(I.a, ~load(I.a)); break;
      case Op::Push: push(load(I.a), I.line); break;
      case Op::Pop: store(I.a, pop(I.line)); break;
      case Op::Jmp: next = (size_t)I.a.imm; break;
      case Op::Je:  if (zf_) next = (size_t)I.a.imm; break;
      case Op::Jne: if (!zf_) next = (size_t)I.a.imm; break;
      case Op::Jl:  if (sf_) next = (size_t)I.a.imm; break;
      case Op::Jle: if (zf_ || sf_) next = (size_t)I.a.imm; break;
      case Op::Jg:  if (!zf_ && !sf_) next = (size_t)I.a.imm; break;
      case Op::Jge: if (!sf_) next = (size_t)I.a.imm; break;
      case Op::Call: push((uint64_t)(rip_ + 1), I.line); next = (size_t)I.a.imm; break;
      case Op::Ret: next = (size_t)pop(I.line); break;
      case Op::Syscall: doSyscall(I.line); break;
    }
    rip_ = next;
    return !halted_;
  }

  void run() { while (step()) {} }

 private:
  static constexpr size_t RAM_SIZE = 65536;
  static constexpr long MAX_STEPS = 1000000;

  Assembler::Program p_;
  Writer write_;
  Reader read_;
  std::vector<uint8_t> ram_;
  uint64_t reg_[16] = {0};
  size_t rip_ = 0;
  bool zf_ = false, sf_ = false;
  bool halted_ = false, cleanExit_ = false;
  long long exitCode_ = 0;
  long steps_ = 0;
  const Instr* last_ = nullptr;

  void setFlags(uint64_t r) { zf_ = (r == 0); sf_ = ((int64_t)r < 0); }
  void alu(const Instr& I, uint64_t r) { setFlags(r); store(I.a, r); }
  void alu1(const Instr& I, uint64_t r) { setFlags(r); store(I.a, r); }

  uint64_t load(const Operand& o) {
    switch (o.kind) {
      case Operand::Reg: return reg_[o.reg];
      case Operand::Imm: return (uint64_t)o.imm;
      case Operand::MemAddr: return load64((uint64_t)o.imm, o.line);
      case Operand::MemReg: return load64(reg_[o.reg], o.line);
      default: xiFail("opérande manquant", o.line);
    }
  }
  void store(const Operand& o, uint64_t v) {
    switch (o.kind) {
      case Operand::Reg: reg_[o.reg] = v; break;
      case Operand::MemAddr: store64((uint64_t)o.imm, v, o.line); break;
      case Operand::MemReg: store64(reg_[o.reg], v, o.line); break;
      default: xiFail("destination invalide", o.line);
    }
  }
  void bounds(uint64_t addr, int line) {
    if (addr + 8 > RAM_SIZE)
      xiFail("accès mémoire hors limites (adresse " +
                     std::to_string((long long)addr) + ")", line);
  }
  uint64_t load64(uint64_t a, int line) {
    bounds(a, line);
    uint64_t v = 0;
    for (int k = 7; k >= 0; --k) v = (v << 8) | ram_[a + k];
    return v;
  }
  void store64(uint64_t a, uint64_t v, int line) {
    bounds(a, line);
    for (int k = 0; k < 8; ++k) ram_[a + k] = (uint8_t)(v >> (8 * k));
  }
  void push(uint64_t v, int line) {
    if (reg_[7] < 8) xiFail("débordement de pile", line);
    reg_[7] -= 8;
    store64(reg_[7], v, line);
  }
  uint64_t pop(int line) {
    if (reg_[7] + 8 > RAM_SIZE)
      xiFail("pile vide (pop/ret de trop ?)", line);
    uint64_t v = load64(reg_[7], line);
    reg_[7] += 8;
    return v;
  }

  void doSyscall(int line) {
    const uint64_t n = reg_[0];              // rax
    if (n == 1) {                            // write(rdi, rsi, rdx)
      uint64_t addr = reg_[4], len = reg_[3];
      if (len > 4096) xiFail("write : longueur > 4096", line);
      if (addr + len > RAM_SIZE)
        xiFail("write : lecture hors mémoire", line);
      std::string out;
      for (uint64_t k = 0; k < len; ++k) out += (char)ram_[addr + k];
      write_(out);
      reg_[0] = len;
    } else if (n == 0) {                     // read(rdi, rsi, rdx)
      std::string s = read_();
      s += '\n';
      uint64_t addr = reg_[4], cap = reg_[3];
      uint64_t cnt = s.size() < cap ? s.size() : cap;
      if (addr + cnt > RAM_SIZE)
        xiFail("read : écriture hors mémoire", line);
      for (uint64_t k = 0; k < cnt; ++k) ram_[addr + k] = (uint8_t)s[k];
      reg_[0] = cnt;
    } else if (n == 60) {                    // exit(rdi)
      halted_ = true;
      cleanExit_ = true;
      exitCode_ = (long long)reg_[5];
    } else {
      xiFail("syscall inconnu au niveau 1 : rax=" +
                     std::to_string((long long)n) +
                     " (0=read, 1=write, 60=exit)", line);
    }
  }
};

}  // namespace xi

// ═══════════════════════ [xi_highlight.hpp] ═══════════════════════
// ============================================================================
//  Xi — coloration partagée (indépendante de l'écran)
//  ---------------------------------------------------------------------------
//  Transforme une ligne source en segments colorés selon la palette Xi.
//  Ce fichier ne dépend NI de l'EADK NI de rien : il se teste sur PC, puis
//  l'app calculatrice l'utilise tel quel pour peindre l'éditeur.
//
//  Palette Xi (couleurs RGB565, format natif de l'écran NumWorks) :
//    Keyword  -> rouge      0xF800
//    String   -> bleu foncé 0x001F
//    Number   -> bleu clair 0x05FF   (nombres ET registres au niveau 1 ? non)
//    Register -> noir       (choix : la même que Default ; classe séparée
//                            pour re-colorier en une ligne plus tard)
//    Comment  -> gris       0x8410
//    Default  -> noir       0x0000
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>


namespace xi {

// Couleurs RGB565 (ce que l'écran NumWorks attend directement).
namespace color {
constexpr uint16_t Red      = 0xF800;  // mots-clés
constexpr uint16_t DarkBlue = 0x001F;  // chaînes
constexpr uint16_t LightBlue= 0x05FF;  // nombres
constexpr uint16_t Gray     = 0x8410;  // commentaires
constexpr uint16_t Black    = 0x0000;  // le reste
constexpr uint16_t White    = 0xFFFF;  // fond
constexpr uint16_t Yellow   = 0xFFE0;  // barre de titre
}  // namespace color

struct Segment {
  std::string text;
  uint16_t fg;
};

inline uint16_t colorForClass(AsmClass c) {
  switch (c) {
    case AsmClass::Keyword:  return color::Red;
    case AsmClass::String:   return color::DarkBlue;
    case AsmClass::Number:   return color::LightBlue;
    case AsmClass::Register: return color::Black;  // classe dédiée, noir pour l'instant
    case AsmClass::Comment:  return color::Gray;
    default:                 return color::Black;
  }
}

// Découpe UNE ligne en segments colorés. Préserve les espaces (essentiel pour
// l'indentation de l'éditeur) en les rattachant en segment noir.
inline std::vector<Segment> colorizeLine(const std::string& line) {
  std::vector<Segment> segs;
  AsmLexer lex(line);
  auto toks = lex.tokenize();
  size_t cursor = 0;  // position déjà émise dans `line`

  auto emitGap = [&](size_t upto) {
    if (upto > cursor) {
      segs.push_back({line.substr(cursor, upto - cursor), color::Black});
      cursor = upto;
    }
  };

  for (const auto& t : toks) {
    size_t start = (size_t)(t.col - 1);  // col est en base 1
    emitGap(start);                       // espaces/indentation avant le token
    segs.push_back({t.text, colorForClass(t.cls)});
    cursor = start + t.text.size();
  }
  emitGap(line.size());  // espaces en fin de ligne éventuels
  return segs;
}

}  // namespace xi

// ═══════════════════════ [xi_menus.hpp] ═══════════════════════
// ============================================================================
//  Xi — contenu de la touche VAR et de la boîte à outils
//  ---------------------------------------------------------------------------
//  Données pures (aucune dépendance écran) : la liste que VAR déroule et
//  l'arbre de la toolbox. L'app EADK lit ces tables pour afficher les menus ;
//  un test PC les parcourt pour vérifier qu'elles sont cohérentes.
// ============================================================================

#include <string>
#include <vector>

namespace xi {

// --- Touche VAR : les mnémoniques du niveau 1, prêtes à insérer. ------------
//     (L'app y ajoutera dynamiquement les étiquettes définies dans le script.)
struct VarEntry { const char* insert; const char* hint; };

inline const std::vector<VarEntry>& varMnemonics() {
  static const std::vector<VarEntry> v = {
      {"mov ",  "copier"},        {"lea ",  "adresse de"},
      {"add ",  "addition"},      {"sub ",  "soustraction"},
      {"imul ", "multiplication"},{"cmp ",  "comparer"},
      {"inc ",  "+1"},            {"dec ",  "-1"},
      {"push ", "empiler"},       {"pop ",  "dépiler"},
      {"jmp ",  "saut"},          {"je ",   "saut si égal"},
      {"jne ",  "saut si différent"}, {"jg ", "saut si >"},
      {"jl ",   "saut si <"},     {"call ", "appel"},
      {"ret",   "retour"},        {"syscall", "appel système"},
  };
  return v;
}

// --- Boîte à outils : sections et entrées. ---------------------------------
struct ToolEntry { const char* label; const char* insert; };
struct ToolSection { const char* title; std::vector<ToolEntry> entries; };

inline const std::vector<ToolSection>& toolbox() {
  static const std::vector<ToolSection> t = {
      {"Squelette", {
          {"Programme complet",
           "bits 64\n\nsection .data\n\nsection .text\nglobal _start\n"
           "_start:\n\n    mov rax, 60\n    xor rdi, rdi\n    syscall\n"},
          {"section .data", "section .data\n"},
          {"section .text", "section .text\n"},
      }},
      {"Registres", {
          {"rax  (accumulateur)", "rax"}, {"rbx  (base)", "rbx"},
          {"rcx  (compteur)", "rcx"},     {"rdx  (données)", "rdx"},
          {"rsi  (source)", "rsi"},       {"rdi  (destination)", "rdi"},
          {"rbp  (base pile)", "rbp"},    {"rsp  (sommet pile)", "rsp"},
          {"r8", "r8"}, {"r9", "r9"}, {"r10", "r10"}, {"r11", "r11"},
          {"r12", "r12"}, {"r13", "r13"}, {"r14", "r14"}, {"r15", "r15"},
      }},
      {"Compilation", {
          {"Afficher du texte (write)",
           "    mov rax, 1\n    mov rdi, 1\n    mov rsi, message\n"
           "    mov rdx, 14\n    syscall\n"},
          {"Lire une entrée (read)",
           "    mov rax, 0\n    mov rdi, 0\n    mov rsi, buffer\n"
           "    mov rdx, 64\n    syscall\n"},
          {"Quitter (exit)",
           "    mov rax, 60\n    xor rdi, rdi\n    syscall\n"},
          {"Donnée texte",
           "message db \"Hello World !\", 10\n"},
      }},
      {"Boucle", {
          {"Compter N fois",
           "    mov rcx, 5\nboucle:\n    push rcx\n\n    pop rcx\n"
           "    dec rcx\n    cmp rcx, 0\n    jne boucle\n"},
      }},
  };
  return t;
}

}  // namespace xi

// ═══════════════════════ [app_asm/src/eadk_bridge.hpp] ═══════════════════════
// ============================================================================
//  Xi — pont vers l'EADK (Epsilon App Kit) de NumWorks
//  ---------------------------------------------------------------------------
//  Sur calculatrice : ces fonctions sont fournies par le firmware (on ne fait
//  que les déclarer). Sur PC (XI_PC_TEST défini), on les émule en dessinant
//  dans un tampon texte, pour vérifier la mise en page sans la vraie machine.
// ============================================================================

#include <cstdint>

namespace eadk {

constexpr uint16_t ScreenWidth = 320;
constexpr uint16_t ScreenHeight = 240;

struct Point { uint16_t x, y; };
struct Rect { uint16_t x, y, width, height; };

// Dimensions de la fonte large de l'EADK (10x18) : ce qui cadre l'éditeur.
constexpr uint16_t CharWidth = 10;
constexpr uint16_t CharHeight = 18;

}  // namespace eadk

#ifndef XI_PC_TEST
// ------------------------------------------------------------ CALCULATRICE --
// Fonctions réelles du firmware NumWorks (ABI C).
extern "C" {
void eadk_display_push_rect_uniform(eadk::Rect r, uint16_t color);
void eadk_display_draw_string(const char* text, eadk::Point p, bool large,
                              uint16_t fg, uint16_t bg);
uint64_t eadk_keyboard_scan();
void eadk_timing_msleep(uint32_t ms);
}

namespace eadk {
inline void fillRect(Rect r, uint16_t c) { eadk_display_push_rect_uniform(r, c); }
inline void drawText(const char* s, Point p, uint16_t fg, uint16_t bg) {
  eadk_display_draw_string(s, p, false, fg, bg);  // false = fonte large 10x18
}
inline uint64_t scanKeyboard() { return eadk_keyboard_scan(); }
inline void sleep(uint32_t ms) { eadk_timing_msleep(ms); }
}  // namespace eadk

// Codes de touches (position dans le mot renvoyé par scan).
namespace key {
constexpr int Up = 1, Down = 2, OK = 4, Back = 5, Home = 6;
constexpr int Var = 15, Toolbox = 16, Exe = 52, Backspace = 17;
}  // namespace key

#else
// -------------------------------------------------------------------- PC ----
// Émulation minimale : on peint dans une grille de caractères qu'on imprime.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace eadk {
struct PCScreen {
  static constexpr int Cols = ScreenWidth / CharWidth;    // 32
  static constexpr int Rows = ScreenHeight / CharHeight;  // 13
  char glyph[Rows][Cols];
  uint16_t fg[Rows][Cols];
  PCScreen() { clear(); }
  void clear() {
    for (int r = 0; r < Rows; r++)
      for (int c = 0; c < Cols; c++) { glyph[r][c] = ' '; fg[r][c] = 0; }
  }
  void dump() const {
    for (int r = 0; r < Rows; r++) {
      for (int c = 0; c < Cols; c++) {
        uint16_t col = fg[r][c];
        const char* a = "\033[0m";
        if (col == 0xF800) a = "\033[31m";
        else if (col == 0x001F) a = "\033[34m";
        else if (col == 0x05FF) a = "\033[96m";
        else if (col == 0x8410) a = "\033[90m";
        std::printf("%s%c\033[0m", a, glyph[r][c]);
      }
      std::putchar('\n');
    }
  }
};
inline PCScreen& pc() { static PCScreen s; return s; }

inline void fillRect(Rect, uint16_t) { /* fond ignoré en mode texte */ }
inline void drawText(const char* s, Point p, uint16_t fg, uint16_t /*bg*/) {
  int col = p.x / CharWidth, row = p.y / CharHeight;
  for (int i = 0; s[i] && col < PCScreen::Cols; i++, col++) {
    if (row >= 0 && row < PCScreen::Rows && col >= 0) {
      pc().glyph[row][col] = s[i];
      pc().fg[row][col] = fg;
    }
  }
}
inline uint64_t scanKeyboard() { return 0; }
inline void sleep(uint32_t) {}
}  // namespace eadk

namespace key {
constexpr int Up = 1, Down = 2, OK = 4, Back = 5, Home = 6;
constexpr int Var = 15, Toolbox = 16, Exe = 52, Backspace = 17;
}  // namespace key
#endif

// ═══════════════════════ [app_asm/src/editor.hpp] ═══════════════════════
// ============================================================================
//  Xi — rendu de l'éditeur (indépendant du matériel)
//  ---------------------------------------------------------------------------
//  Dessine l'écran façon app Python d'Epsilon : barre de titre jaune, numéros
//  de ligne gris à gauche, code colorié à la palette Xi. Ne parle qu'au pont
//  EADK, donc identique sur PC (test) et sur calculatrice.
// ============================================================================

#include <string>
#include <vector>


namespace xi {

class Editor {
 public:
  void setLines(std::vector<std::string> lines) { lines_ = std::move(lines); }
  const std::vector<std::string>& lines() const { return lines_; }
  int cursorLine() const { return cursor_; }
  void moveUp()   { if (cursor_ > 0) cursor_--; ensureVisible(); }
  void moveDown() { if (cursor_ + 1 < (int)lines_.size()) cursor_++; ensureVisible(); }

  void render() const {
    using namespace eadk;
    // Fond blanc.
    fillRect({0, 0, ScreenWidth, ScreenHeight}, color::White);
    // Barre de titre jaune + "ASM" centré (façon "PYTHON").
    fillRect({0, 0, ScreenWidth, CharHeight}, color::Yellow);
    drawTitle("ASM");

    const int gutter = 3 * CharWidth;  // largeur des numéros de ligne
    int y = CharHeight;                // sous la barre de titre
    for (int i = topLine_;
         i < (int)lines_.size() && y + CharHeight <= ScreenHeight;
         i++, y += CharHeight) {
      // Numéro de ligne (gris), aligné à droite du gutter.
      char num[8];
      formatLineNo(num, i + 1);
      drawText(num, {0, (uint16_t)y}, color::Gray, color::White);
      // Ligne surlignée si c'est celle du curseur (léger fond).
      // (En mode texte PC, le fond est ignoré ; sur calculatrice il ressort.)
      if (i == cursor_)
        fillRect({(uint16_t)gutter, (uint16_t)y,
                  (uint16_t)(ScreenWidth - gutter), CharHeight}, 0xE73C);
      // Code colorié.
      int x = gutter;
      for (const auto& seg : colorizeLine(lines_[i])) {
        drawText(seg.text.c_str(), {(uint16_t)x, (uint16_t)y}, seg.fg,
                 color::White);
        x += (int)seg.text.size() * CharWidth;
      }
    }
  }

 private:
  std::vector<std::string> lines_;
  int cursor_ = 0;
  mutable int topLine_ = 0;

  static constexpr int visibleRows() {
    return (eadk::ScreenHeight - eadk::CharHeight) / eadk::CharHeight;
  }
  void ensureVisible() {
    if (cursor_ < topLine_) topLine_ = cursor_;
    else if (cursor_ >= topLine_ + visibleRows())
      topLine_ = cursor_ - visibleRows() + 1;
  }
  static void formatLineNo(char* out, int n) {
    // 3 colonnes, aligné à droite : "  1", " 12", "123".
    if (n >= 100) { out[0] = '0' + (n / 100) % 10; out[1] = '0' + (n / 10) % 10; out[2] = '0' + n % 10; }
    else if (n >= 10) { out[0] = ' '; out[1] = '0' + (n / 10); out[2] = '0' + n % 10; }
    else { out[0] = ' '; out[1] = ' '; out[2] = '0' + n; }
    out[3] = '\0';
  }
  static void drawTitle(const char* t) {
    int len = 0; while (t[len]) len++;
    uint16_t x = (eadk::ScreenWidth - len * eadk::CharWidth) / 2;
    eadk::drawText(t, {x, 0}, color::Black, color::Yellow);
  }
};

}  // namespace xi

// ═══════════════════════ [app_asm/src/xi_app.hpp] ═══════════════════════
// ============================================================================
//  Xi — la couche application : éditeur + console + VAR + boîte à outils
// ============================================================================

namespace xi {

inline const char* kDemoSource() {
  return
      "bits 64\n"
      "\n"
      "section .data\n"
      "message db \"Hello World !\", 10\n"
      "\n"
      "section .text\n"
      "global _start\n"
      "_start:\n"
      "    mov rax, 1\n"
      "    mov rdi, 1\n"
      "    mov rsi, message\n"
      "    mov rdx, 14\n"
      "    syscall\n"
      "\n"
      "    mov rax, 60\n"
      "    xor rdi, rdi\n"
      "    syscall\n";
}

inline std::vector<std::string> splitLines(const std::string& src) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : src) {
    if (c == '\n') { out.push_back(cur); cur.clear(); }
    else if (c != '\r') cur += c;
  }
  if (!cur.empty()) out.push_back(cur);
  if (out.empty()) out.push_back("");
  return out;
}

inline std::string joinLines(const std::vector<std::string>& v) {
  std::string s;
  for (const auto& l : v) { s += l; s += '\n'; }
  return s;
}

// ------------------------------------------------------------- Console -----
// Reçoit la sortie des syscalls write et les messages système, et se dessine
// comme la "Console d'exécution" de l'app Python.
class Console {
 public:
  void write(const std::string& raw) {
    for (char c : raw) {
      if (c == '\n') { newline(); continue; }
      if (current_.size() >= 32) newline();  // repli aux 32 colonnes
      current_ += c;
    }
  }
  void note(const std::string& text, uint16_t col) {
    flushCurrent();
    lines_.push_back({text, col});
  }
  void render() const {
    using namespace eadk;
    fillRect({0, 0, ScreenWidth, ScreenHeight}, color::White);
    fillRect({0, 0, ScreenWidth, CharHeight}, color::Yellow);
    drawText("ASM", {(uint16_t)((ScreenWidth - 3 * CharWidth) / 2), 0},
             color::Black, color::Yellow);
    auto all = lines_;
    if (!current_.empty()) all.push_back({current_, color::Black});
    const int rows = ScreenHeight / CharHeight - 1;
    size_t first = all.size() > (size_t)rows ? all.size() - (size_t)rows : 0;
    int y = CharHeight;
    for (size_t i = first; i < all.size(); i++, y += CharHeight)
      drawText(all[i].first.c_str(), {0, (uint16_t)y}, all[i].second,
               color::White);
  }

 private:
  void newline() {
    lines_.push_back({current_, color::Black});
    current_.clear();
  }
  void flushCurrent() { if (!current_.empty()) newline(); }
  std::vector<std::pair<std::string, uint16_t>> lines_;
  std::string current_;
};

// ------------------------------------------------ Exécuter un programme ----
inline void runProgramInner(const std::string& source, Console& out) {
  AsmLexer lex(source);
  auto prog = Assembler::assemble(lex.tokenize());
  X64VM vm(std::move(prog),
           [&](const std::string& s) { out.write(s); },
           []() { return std::string(); });  // read : niveau 2
  vm.run();
  if (vm.exitedCleanly())
    out.note("- exit(" + std::to_string(vm.exitCode()) + ") -", color::Gray);
  else
    out.note("- fin sans exit (syscall 60) -", color::Gray);
}

inline void runProgram(const std::string& source, Console& out) {
  if (setjmp(xiRecovery()) != 0) {
    // xiFail() nous ramène ici, message et ligne déjà enregistrés.
    const AsmError& e = xiLastError();
    out.note("Erreur ligne " + std::to_string(e.line) + " :", color::Red);
    out.note(e.msg, color::Red);
    return;
  }
  runProgramInner(source, out);
}

// --------------------------------------------- Listes (VAR, boîte à outils) -
class ListView {
 public:
  void set(std::vector<std::string> items, const char* title) {
    items_ = std::move(items);
    title_ = title;
    top_ = 0;
  }
  void scroll(int d) {
    int rows = visibleRows();
    int maxTop = (int)items_.size() > rows ? (int)items_.size() - rows : 0;
    top_ += d;
    if (top_ < 0) top_ = 0;
    if (top_ > maxTop) top_ = maxTop;
  }
  void render() const {
    using namespace eadk;
    fillRect({0, 0, ScreenWidth, ScreenHeight}, color::White);
    fillRect({0, 0, ScreenWidth, CharHeight}, color::Yellow);
    int tlen = 0;
    while (title_[tlen]) tlen++;
    drawText(title_, {(uint16_t)((ScreenWidth - tlen * CharWidth) / 2), 0},
             color::Black, color::Yellow);
    int y = CharHeight;
    for (int i = top_; i < (int)items_.size() && y + CharHeight <= ScreenHeight;
         i++, y += CharHeight)
      drawText(items_[i].c_str(), {0, (uint16_t)y}, color::Black, color::White);
  }

 private:
  static int visibleRows() { return eadk::ScreenHeight / eadk::CharHeight - 1; }
  std::vector<std::string> items_;
  const char* title_ = "";
  int top_ = 0;
};

inline std::vector<std::string> varListStrings() {
  std::vector<std::string> v;
  for (const auto& e : varMnemonics()) {
    std::string s = e.insert;
    while (s.size() < 10) s += ' ';
    v.push_back(s + e.hint);
  }
  return v;
}

inline std::vector<std::string> toolboxStrings() {
  std::vector<std::string> v;
  for (const auto& sec : toolbox()) {
    v.push_back(std::string("[") + sec.title + "]");
    for (const auto& e : sec.entries) v.push_back(std::string("  ") + e.label);
  }
  return v;
}

inline bool pressed(uint64_t now, uint64_t prev, int k) {
  return ((now >> k) & 1) && !((prev >> k) & 1);
}

}  // namespace xi

#ifndef XI_PC_TEST
// ======================================================== CALCULATRICE =====
extern "C" const char eadk_app_name[] = "ASM Xi";
extern "C" const uint32_t eadk_api_level = 0;      // nom protégé par le Makefile
extern "C" const uint32_t eadk_app_api_level = 0;  // alias de prudence

namespace xi {

inline void listLoop(const std::vector<std::string>& items, const char* title) {
  ListView lv;
  lv.set(items, title);
  lv.render();
  uint64_t prev = eadk::scanKeyboard();
  while (true) {
    uint64_t k = eadk::scanKeyboard();
    if (pressed(k, prev, key::Back) || pressed(k, prev, key::OK)) return;
    if (pressed(k, prev, key::Up)) { lv.scroll(-1); lv.render(); }
    if (pressed(k, prev, key::Down)) { lv.scroll(1); lv.render(); }
    prev = k;
    eadk::sleep(30);
  }
}

inline void runXi() {
  Editor ed;
  ed.setLines(splitLines(kDemoSource()));
  bool inConsole = false;
  Console out;
  ed.render();
  uint64_t prev = eadk::scanKeyboard();
  while (true) {
    uint64_t k = eadk::scanKeyboard();
    if (pressed(k, prev, key::Home)) return;  // Home : quitter l'app
    if (!inConsole) {
      if (pressed(k, prev, key::Up)) { ed.moveUp(); ed.render(); }
      else if (pressed(k, prev, key::Down)) { ed.moveDown(); ed.render(); }
      else if (pressed(k, prev, key::Exe) || pressed(k, prev, key::OK)) {
        out = Console();
        out.note("> run", color::Gray);
        runProgram(joinLines(ed.lines()), out);
        inConsole = true;
        out.render();
      } else if (pressed(k, prev, key::Var)) {
        listLoop(varListStrings(), "VAR");
        ed.render();
      } else if (pressed(k, prev, key::Toolbox)) {
        listLoop(toolboxStrings(), "BOITE A OUTILS");
        ed.render();
      }
    } else {
      if (pressed(k, prev, key::Back)) { inConsole = false; ed.render(); }
    }
    prev = k;
    eadk::sleep(30);
  }
}

}  // namespace xi

extern "C" void eadk_main() { xi::runXi(); }
#endif  // calculatrice

#ifdef XI_PC_TEST
// ================================================================ TEST PC ===
int main() {
  using namespace xi;
  Editor ed;
  ed.setLines(splitLines(kDemoSource()));
  ed.render();
  std::puts("=== ECRAN 1 : l'editeur (fleches pour bouger, EXE pour lancer) ===");
  eadk::pc().dump();

  Console out;
  out.note("> run", color::Gray);
  runProgram(kDemoSource(), out);
  eadk::pc().clear();
  out.render();
  std::puts("");
  std::puts("=== ECRAN 2 : la console apres EXE ===");
  eadk::pc().dump();
  return 0;
}
#endif  // PC
