// =============================================================================
// Ide/web/app.js  -  the Citu IDE in the browser
// =============================================================================
// Left: workspace files (new / rename / delete). Centre: the editor, the
// pipeline strip (one box per phase) and the views of what the selected
// phase produced. Right: the compiler's C++ sources, one folder per phase.
// Everything is computed by the C++ server (citu-ide); this file only draws.
// =============================================================================
"use strict";

const State = { Files: [], CurrentName: null, Result: null, Language: null, Phase: "phase2", Tab: null, Dirty: false };
const Element = Id => document.getElementById(Id);
const Escape = Text => String(Text).replace(/[&<>"]/g, C => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[C]));

// ---- talking to the server ------------------------------------------------------------------------
async function Api(Path, Options = {}) {
  const Response = await fetch(Path, Options);
  const Data = await Response.json();
  if (!Response.ok || Data.error && typeof Data.error === "string") throw new Error(Data.error || Response.statusText);
  return Data;
}

// ---- editor with syntax colouring --------------------------------------------------------------
const CituKeywords = new Set(["main", "agar", "magar", "jab", "tak", "input", "print", "meindalo"]);
const CituTypes = new Set(["int", "bool"]);

function HighlightCitu(Text, ErrorLine) {
  const Pattern = /(\/\/[^\n]*|\/\*[\s\S]*?(?:\*\/|$))|("(?:\\.|[^"\\\n])*"?)|(\b\d+\b)|([A-Za-z_]\w*)|(&&|\|\||==|!=|<=|>=|\+\+|--|[-+*/%<>!=(){};])/g;
  let Out = "", Last = 0, Match;
  while ((Match = Pattern.exec(Text))) {
    Out += Escape(Text.slice(Last, Match.index));
    const [Whole, Comment, String_, Number_, Word, Operator] = Match;
    let Class = "";
    if (Comment) Class = "TokComment";
    else if (String_) Class = "TokString";
    else if (Number_) Class = "TokNumber";
    else if (Word) Class = CituKeywords.has(Word) ? "TokKeyword" : CituTypes.has(Word) ? "TokType" : (Word === "true" || Word === "false") ? "TokBool" : "";
    else if (Operator) Class = "TokOperator";
    Out += Class ? `<span class="${Class}">${Escape(Whole)}</span>` : Escape(Whole);
    Last = Match.index + Whole.length;
  }
  Out += Escape(Text.slice(Last));
  return Out + "\n";
}

function RefreshEditor() {
  const Text = Element("Editor").value;
  Element("Highlight").innerHTML = HighlightCitu(Text);
  const Count = Text.split("\n").length;
  const ErrorLine = State.Result && State.Result.error ? State.Result.error.line : -1;
  Element("Gutter").innerHTML = Array.from({ length: Count }, (_, Index) =>
    `<div class="${Index + 1 === ErrorLine ? "ErrorLine" : ""}">${Index + 1}</div>`).join("");
  SyncScroll();
}

function SyncScroll() {
  const Editor = Element("Editor");
  Element("Highlight").scrollTop = Editor.scrollTop;
  Element("Highlight").scrollLeft = Editor.scrollLeft;
  Element("Gutter").scrollTop = Editor.scrollTop;
}

// Select line:column .. + Length in the editor (columns count characters from 1).
function SelectInEditor(Line, Column, Length) {
  const Editor = Element("Editor"), Lines = Editor.value.split("\n");
  let Offset = 0;
  for (let Index = 0; Index < Line - 1 && Index < Lines.length; Index++) Offset += Lines[Index].length + 1;
  Offset += Math.max(0, Column - 1);
  Editor.focus();
  Editor.setSelectionRange(Offset, Offset + Math.max(1, Length));
  Editor.scrollTop = Math.max(0, (Line - 4) * 20);
  SyncScroll();
}

// ---- left sidebar: workspace files ---------------------------------------------------------------
async function LoadFiles(Select) {
  State.Files = await Api("/api/workspace");
  const List = Element("FileList");
  List.innerHTML = State.Files.map(File =>
    `<li data-name="${Escape(File.name)}" class="${File.name === (Select || State.CurrentName) ? "Active" : ""}">${Escape(File.name)}</li>`).join("");
  if (Select) await OpenFile(Select);
  else if (!State.CurrentName && State.Files.length) await OpenFile(State.Files[0].name);
}

async function OpenFile(Name) {
  if (State.Dirty && State.CurrentName) await SaveFile();
  const Data = await Api("/api/file?name=" + encodeURIComponent(Name));
  State.CurrentName = Name;
  State.Dirty = false;
  Element("Editor").value = Data.text;
  Element("CurrentFile").textContent = Name;
  document.querySelectorAll("#FileList li").forEach(Item => Item.classList.toggle("Active", Item.dataset.name === Name));
  State.Result = null;
  RefreshEditor();
  RenderPipeline();
  RenderPhase();
}

async function SaveFile() {
  if (!State.CurrentName) return;
  await Api("/api/file?name=" + encodeURIComponent(State.CurrentName), { method: "POST", body: Element("Editor").value });
  State.Dirty = false;
  Element("CurrentFile").textContent = State.CurrentName;
}

function AskName(Message, Suggested) {
  let Name = prompt(Message, Suggested);
  if (!Name) return null;
  Name = Name.trim();
  if (!Name.endsWith(".citu")) Name += ".citu";
  return Name;
}

async function NewFile() {
  const Name = AskName("Name of the new file:", "my_program.citu");
  if (!Name) return;
  try { await Api("/api/new?name=" + encodeURIComponent(Name), { method: "POST" }); await LoadFiles(Name); } catch (Problem) { alert(Problem.message); }
}

async function RenameFile() {
  if (!State.CurrentName) return;
  const Name = AskName("New name for " + State.CurrentName + ":", State.CurrentName);
  if (!Name || Name === State.CurrentName) return;
  try {
    await SaveFile();
    await Api(`/api/rename?from=${encodeURIComponent(State.CurrentName)}&to=${encodeURIComponent(Name)}`, { method: "POST" });
    State.CurrentName = null;
    await LoadFiles(Name);
  } catch (Problem) { alert(Problem.message); }
}

async function DeleteFile() {
  if (!State.CurrentName || !confirm("Delete " + State.CurrentName + "? This cannot be undone.")) return;
  try {
    await Api("/api/delete?name=" + encodeURIComponent(State.CurrentName), { method: "POST" });
    State.CurrentName = null;
    State.Dirty = false;
    await LoadFiles();
  } catch (Problem) { alert(Problem.message); }
}

// ---- right sidebar: compiler sources ---------------------------------------------------------------
async function LoadSources() {
  const Tree = await Api("/api/sources");
  Element("SourceTree").innerHTML = Tree.map((Folder, Index) => `
    <div class="Folder ${Index > 6 ? "Closed" : ""}">
      <div class="FolderHead"><span class="Caret">${Index > 6 ? "&#9656;" : "&#9662;"}</span>${Escape(Folder.title)}</div>
      <div class="Summary">${Escape(Folder.summary)}</div>
      <ul>${Folder.files.map(File => `<li data-path="${Escape(File.path)}" title="${Escape(File.path)}">${Escape(File.name)}
        <small>${Escape(File.description || "")} · ${File.lines} lines</small></li>`).join("")}</ul>
    </div>`).join("");
}

function HighlightSource(Text, Path) {
  const IsCode = /\.(cpp|hpp|js)$/.test(Path);
  const Words = new Set(["class", "struct", "public", "private", "protected", "const", "static", "return", "if", "else", "for", "while",
    "do", "switch", "case", "break", "continue", "namespace", "using", "include", "void", "bool", "int", "char", "auto", "true", "false",
    "nullptr", "throw", "try", "catch", "new", "delete", "virtual", "override", "enum", "template", "typename", "inline", "constexpr",
    "function", "let", "var", "async", "await", "this", "of", "in", "def", "import", "from", "pragma", "operator", "explicit", "default"]);
  const Pattern = IsCode
    ? /(\/\/[^\n]*|\/\*[\s\S]*?\*\/)|("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|`[^`]*`)|(\b\d+(?:\.\d+)?\b|\b0x[0-9a-fA-F]+\b)|(#?[A-Za-z_]\w*)/g
    : /(;[^\n]*|#[^\n]*|\(\*[\s\S]*?\*\))|("(?:\\.|[^"\\\n])*")|(\b\d+\b|\b0x[0-9a-fA-F]+\b)|([A-Za-z_.][\w.]*)/g;
  let Out = "", Last = 0, Match;
  while ((Match = Pattern.exec(Text))) {
    Out += Escape(Text.slice(Last, Match.index));
    const [Whole, Comment, String_, Number_, Word] = Match;
    let Class = Comment ? "TokComment" : String_ ? "TokString" : Number_ ? "TokNumber" : "";
    if (Word) Class = Words.has(Word.replace("#", "")) || Word.startsWith("#") ? "TokKeyword" : /^[A-Z]/.test(Word) ? "TokType" : "";
    Out += Class ? `<span class="${Class}">${Escape(Whole)}</span>` : Escape(Whole);
    Last = Match.index + Whole.length;
  }
  Out += Escape(Text.slice(Last));
  return Out.split("\n").map(Line => `<span class="L">${Line || " "}</span>`).join("");
}

async function ShowSource(Path) {
  const Data = await Api("/api/source?path=" + encodeURIComponent(Path));
  Element("ViewerTitle").textContent = Path;
  Element("ViewerBody").innerHTML = `<pre class="SourceLines">${HighlightSource(Data.text, Path)}</pre>`;
  Element("SourceOverlay").hidden = false;
}

// ---- running the compiler ------------------------------------------------------------------------
async function RunAll() {
  if (!State.CurrentName) return;
  const Button = Element("RunButton");
  Button.disabled = true;
  Button.textContent = "Running...";
  try {
    State.Result = await Api("/api/run", { method: "POST", body: JSON.stringify({
      name: State.CurrentName, source: Element("Editor").value,
      level: Number(Element("LevelSelect").value), input: Element("InputBox").value }) });
    State.Dirty = false;
    Element("CurrentFile").textContent = State.CurrentName;
    if (State.Result.error) State.Phase = State.Result.error.phase === "run" ? "run" : State.Result.error.phase;
    else if (["phase1"].includes(State.Phase)) State.Phase = "phase2";
    State.Tab = null;
  } catch (Problem) {
    alert("The IDE server did not answer: " + Problem.message);
  } finally {
    Button.disabled = false;
    Button.innerHTML = "&#9654; Run all phases";
  }
  RefreshEditor();
  RenderPipeline();
  RenderPhase();
}

// ---- the phases ------------------------------------------------------------------------------------
const Phases = [
  { Id: "phase1", Title: "Phase 1", Name: "Language & grammar", Needs: null,
    Tabs: ["Grammar (EBNF)", "Rules", "Keywords & operators", "LL(1): FIRST / FOLLOW"] },
  { Id: "phase2", Title: "Phase 2", Name: "Lexer & parser", Needs: "parser", Timing: ["lexer", "parser"],
    Tabs: ["Tokens", "Parse tree", "AST", "AST (JSON)"] },
  { Id: "phase3", Title: "Phase 3", Name: "Semantic analysis", Needs: "semantic", Timing: ["semantic"],
    Tabs: ["Symbol table", "Scopes", "Checks made", "Annotated AST"] },
  { Id: "phase4", Title: "Phase 4", Name: "Code generation", Needs: "codegen", Timing: ["ir_O0", "ir_O1"],
    Tabs: ["IR -O0 (plain)", "IR -O1 (optimized)", "Optimizations", "Backpatching", "Instruction set"] },
  { Id: "phase5", Title: "Phase 5", Name: "Optimization", Needs: "optimizer", Timing: ["ir_O2", "ir_O3"],
    Tabs: ["Stages", "Control-flow graph", "Optimizer reports", "Levels compared"] },
  { Id: "phase6", Title: "Phase 6", Name: "Assembly & linking", Needs: "backend", Timing: ["backend"],
    Tabs: ["Assembly (.casm)", "Object file (.cobj)", "Runtime library", "Link map", "Executable (.cxe)"] },
  { Id: "run", Title: "Run", Name: "Virtual machine", Needs: "run", Timing: ["run"], Tabs: ["Output"] },
  { Id: "files", Title: "Files", Name: "Generated files", Needs: null, Tabs: ["All files"] },
];

// Phase 4 part 2 (-O1), in the order the passes run. Key is the counter in the optimizer report.
const Phase4Optimizations = [
  { Name: "Constant folding", Pass: "pass 1 · AST", Key: "folded", Example: "2 * 3 + 1  →  7",
    Text: "An expression made only of constants is worked out at compile time. The result replaces it, so no instructions are emitted for that arithmetic." },
  { Name: "Algebraic simplification", Pass: "pass 1 · AST", Key: "simplified", Example: "x + 0 → x,  b == true → b,  !!x → x",
    Text: "Operations that cannot change the value (adding 0, multiplying by 1, double negation, comparing a bool with true/false) are dropped. Only the useful operand is kept." },
  { Name: "Constant-condition (dead branch) elimination", Pass: "pass 1 · AST", Key: "branches_removed", Example: "agar (true) A magar B  →  A",
    Text: "When an agar or jab tak condition is a constant after folding, the branch that can never run is deleted. jab tak (false) disappears completely." },
  { Name: "Conditions compiled into jumps", Pass: "pass 2 · code generation", Key: null, Example: "a && b: two JUMP_IF_FALSE, no PUSH_BOOL",
    Text: "A condition no longer builds a true/false value on the stack and then tests it. Each part of && / || jumps straight to the false branch or into the body as soon as the answer is known." },
  { Name: "Jump threading", Pass: "pass 3 · peephole", Key: "jumps_threaded", Example: "JUMP L1 … L1: JUMP L2  →  JUMP L2",
    Text: "A jump whose target is another JUMP is pointed straight at the final destination. At run time the chain of jumps is skipped." },
  { Name: "Redundant jump removal", Pass: "pass 3 · peephole", Key: "jumps_removed", Example: "5: JUMP 6  →  (removed)",
    Text: "A JUMP to the very next instruction does nothing. It is deleted and every jump target is renumbered." },
  { Name: "Unreachable code removal", Pass: "pass 3 · peephole", Key: "unreachable_removed", Example: "code after an unconditional JUMP",
    Text: "Instructions that no path from the start can reach are deleted. HALT is always kept, even after an endless loop." },
  { Name: "Unused declaration removal", Pass: "pass 3 · peephole", Key: "unused_decl_removed", Example: "DECL SY004 t int (t never used)",
    Text: "A DECL of a variable that nothing reads or writes is removed. The variable then costs nothing at run time." },
];

function PhaseStatus(Phase) {
  const Result = State.Result;
  if (Phase.Id === "phase1") return "Ok";
  if (!Result) return "";
  if (Phase.Id === "files") return Result.files && Result.files.length ? "Ok" : "";
  if (Result.reached.includes(Phase.Needs)) return "Ok";
  if (Result.error && Result.error.phase === Phase.Id) return "Failed";
  return "Skipped";
}

function RenderPipeline() {
  Element("Pipeline").innerHTML = Phases.map(Phase => {
    const Status = PhaseStatus(Phase);
    let Note = Phase.Name;
    if (State.Result && Phase.Timing && Status === "Ok")
      Note += " · " + (Phase.Timing.reduce((Sum, Key) => Sum + (State.Result.timings[Key] || 0), 0) / 1000).toFixed(2) + " ms";
    return `<div class="Stage ${Status} ${State.Phase === Phase.Id ? "Selected" : ""}" data-phase="${Phase.Id}">
      <b>${Phase.Title}</b><small>${Escape(Note)}</small></div>`;
  }).join("");
  const Error_ = State.Result && State.Result.error;
  const Banner = Element("ErrorBanner");
  Banner.hidden = !Error_;
  if (Error_) Banner.innerHTML = `&#9888; ${Escape(Error_.stage)} error` + (Error_.line ? ` at line ${Error_.line}, column ${Error_.column}` : "") +
    `: ${Escape(Error_.message)} <button id="JumpToError">show in editor</button>`;
}

// ---- the real files on disk, shown as extra tabs of the phase that wrote them ------------------------
const FileNotes = {
  "tokens.json": "The lexer's output: every token with its kind, lexeme, line and column.",
  "ast.json": "The AST with semantic annotations: the parser's tree after Phase 3 has checked it, so each expression carries its type and each name its symbol.",
  "symbols.json": "The symbol table and the scopes from semantic analysis.",
  "ir.json": "The stack-machine code (IR) for the optimization level chosen at the top",
  "output.txt": "Everything the program printed when it ran on the virtual machine.",
  "diagnostics.json": "Error details: written only when validation fails (stage, message, line and column).",
};
function FilePhases(File) {
  const Name = File.path.split("/").pop();
  if (File.path.startsWith("build/lib/")) return State.Result.reached.includes("backend") ? ["phase6"] : [];   // shared, left from earlier runs
  if (Name === "tokens.json") return ["phase2"];
  if (Name === "symbols.json" || Name === "ast.json") return ["phase3"];
  if (Name === "ir.json") return ["phase4", "phase5"];
  if (Name === "output.txt") return ["run"];
  if (Name === "diagnostics.json") return [...new Set(["phase3", State.Result.error ? State.Result.error.phase : "phase3"])];
  if (/\.(casm|cobj|cxe|map)$/.test(Name)) return ["phase6"];
  return [];
}
// Phase 3 always lists its three outputs; one that was not written gets a tab that says why.
const PhaseOutputs = { phase3: ["symbols.json", "ast.json", "diagnostics.json"] };
function PhaseFiles(Phase) {
  if (!State.Result) return [];
  const Files = State.Result.files || [];
  const Found = Files.map((File, Index) => {
    const Name = File.path.split("/").pop();
    return { File, Index, Tab: File.path.startsWith("build/lib/") ? "lib/" + Name : Name };
  }).filter(Item => FilePhases(Item.File).includes(Phase.Id));
  const Expected = PhaseOutputs[Phase.Id];
  if (!Expected) return Found;
  return Expected.map(Name => Found.find(Item => Item.Tab === Name) || { Tab: Name, Missing: true })
    .concat(Found.filter(Item => !Expected.includes(Item.Tab)));
}
function MissingNote(Name) {
  const Error_ = State.Result.error;
  if (Name === "diagnostics.json")
    return Error_ ? `Not written, because the compilation stopped in ${Escape(Error_.stage)} with its own report (see the error banner).`
                  : "Not written: semantic analysis found no errors, so there is nothing to report. Introduce an error " +
                    "(for example <code>int x meindalo true;</code>) and run again to see it.";
  return `Not written, because ${Error_ ? Escape(Error_.stage) + " stopped the compilation first" : "this phase did not finish"}. ` +
    "It is only saved once semantic analysis passes; see <b>diagnostics.json</b> for the error.";
}
function FileNote(Name) {
  if (Name === "ir.json") return `${FileNotes[Name]} (<b>-O${State.Result.level}</b>).`;
  if (FileNotes[Name]) return FileNotes[Name];
  if (Name.endsWith(".casm")) return "The assembly text the emitter wrote.";
  if (Name.endsWith(".cobj")) return "The object file the assembler made from the .casm (binary: decoded first, then the raw bytes).";
  if (Name.endsWith(".cxe")) return "The executable the linker produced (binary: decoded first, then the raw bytes).";
  if (Name.endsWith(".map")) return "The linker's map: where every section and symbol ended up.";
  if (Name.endsWith(".clib")) return "The runtime library (archive of .cobj members) the linker pulled from.";
  return "A file written by this phase.";
}

function RenderPhase() {
  const Phase = Phases.find(Item => Item.Id === State.Phase);
  const FileTabs = Phase.Id === "files" ? [] : PhaseFiles(Phase);
  if (!State.Tab || !(Phase.Tabs.includes(State.Tab) || FileTabs.some(Item => Item.Tab === State.Tab))) State.Tab = Phase.Tabs[0];
  const Button = (Tab, Extra) =>
    `<button class="${Extra}${Tab === State.Tab ? " Active" : ""}" data-tab="${Escape(Tab)}">${Escape(Tab)}</button>`;
  Element("SubTabs").innerHTML = Phase.Tabs.map(Tab => Button(Tab, "")).join("") +
    (FileTabs.length ? `<span class="TabLabel">Files written:</span>` + FileTabs.map(Item => Button(Item.Tab, "FileTab")).join("") : "");
  const View = Element("PhaseView");
  View.innerHTML = "";
  if (Phase.Id !== "phase1" && !State.Result) {
    View.innerHTML = `<div class="Empty">Press <b>Run all phases</b> (Ctrl+Enter) to compile <b>${Escape(State.CurrentName || "")}</b> and see what ${Escape(Phase.Title)} produces.</div>`;
    return;
  }
  const FileTab = FileTabs.find(Item => Item.Tab === State.Tab);
  if (FileTab && FileTab.Missing) {
    View.innerHTML = Explain(`${FileNote(FileTab.Tab)}`) + `<div class="Empty">${MissingNote(FileTab.Tab)}</div>`;
    return;
  }
  if (FileTab) {
    View.innerHTML = Explain(`${FileNote(FileTab.Tab.split("/").pop())} This is the real file on disk: <code>Presentation/workspace/${Escape(FileTab.File.path)}</code>.`) +
      `<div class="FileContent" id="FileContent"></div>`;
    ShowGeneratedFile(FileTab.Index);
    return;
  }
  const Draw = Views[Phase.Id + "/" + State.Tab];
  try { Draw(View, State.Result || {}); } catch (Problem) {
    View.innerHTML = `<div class="Empty">${Escape(Phase.Title)} did not produce this output` +
      (State.Result && State.Result.error ? ` because ${Escape(State.Result.error.stage)} stopped the compilation.` : ".") + "</div>";
    console.error(Problem);
  }
}

// ---- small HTML helpers -------------------------------------------------------------------------
const Explain = Html => `<p class="Explain">${Html}</p>`;
const Code = Text => `<pre class="Code">${Escape(Text)}</pre>`;
const StatBox = (Value, Label) => `<div class="Stat"><b>${Escape(Value)}</b><span>${Escape(Label)}</span></div>`;
function Table(Headers, Rows, RowAttributes) {
  return `<table class="Grid"><tr>${Headers.map(Header => `<th>${Escape(Header)}</th>`).join("")}</tr>` +
    Rows.map((Row, Index) => `<tr ${RowAttributes ? RowAttributes(Index) : ""}>${Row.map(Cell => `<td class="Mono">${Cell}</td>`).join("")}</tr>`).join("") + "</table>";
}
function Require(Value) { if (Value === undefined || Value === null) throw new Error("missing"); return Value; }

function ListingWithAssembly(Text) { return `<pre class="Code SourceLines">${HighlightSource(Text, "program.casm")}</pre>`; }

// ---- every view ----------------------------------------------------------------------------------
const Views = {
  // Phase 1 ------------------------------------------------------------------------------------
  "phase1/Grammar (EBNF)": View => WithLanguage(View, Language => {
    View.innerHTML = Explain("Phase 1 defines the language: the words and symbols it has (the tokens) and how they may be put together " +
      "(the grammar). The grammar below is written in EBNF. It is the contract the lexer and parser of Phase 2 follow.") + Code(Language.grammar_file);
  }),
  "phase1/Rules": View => WithLanguage(View, Language => {
    View.innerHTML = Explain("One parser method per rule: <b>ParseStatement</b> for Statement, <b>ParseLevel</b> for the six binary levels, and so on.") +
      Table(["Rule", "EBNF", "Meaning"], Language.rules.map(Rule => [Escape(Rule.name), Escape(Rule.ebnf), Escape(Rule.meaning)]));
  }),
  "phase1/Keywords & operators": View => WithLanguage(View, Language => {
    View.innerHTML = `<div class="Columns">
      <div>${"<h3>Keywords</h3>" + Table(["Word", "Token kind"], Language.keywords.map(Item => [Escape(Item.word), Escape(Item.kind)]))}</div>
      <div>${"<h3>Operators (longest match first)</h3>" + Table(["Text", "Token kind"],
        Language.two_char_operators.concat(Language.one_char_operators).map(Item => [Escape(Item.text), Escape(Item.kind)]))}</div>
      <div>${"<h3>Precedence, lowest first</h3>" + Table(["Rule", "Operators"], Language.precedence.map(Level => [Escape(Level.rule), Escape(Level.operators.join("  "))])) +
        "<h3>Token kinds</h3>" + Table(["Kind", "Meaning"], Language.token_kinds.map(Item => [Escape(Item.kind), Escape(Item.description)]))}</div></div>`;
  }),
  "phase1/LL(1): FIRST / FOLLOW": View => WithLanguage(View, Language => {
    View.innerHTML = Explain(`The parser is <b>LL(1)</b>: it reads the input <b>L</b>eft to right, builds a <b>L</b>eftmost derivation, and decides every
      choice by looking at <b>1</b> token. That works because, for every rule with alternatives, the FIRST sets of the alternatives do not overlap,
      and an optional part's FIRST set does not overlap what can FOLLOW it. Two things were done to the grammar to make this true:
      <b>left factoring</b> (AssignStmt and UpdateStmt both start with IDENT, so the parser reads the IDENT and then looks at
      <code>meindalo</code>, <code>++</code> or <code>--</code>) and <b>no left recursion</b> (AddExpr = MulExpr { ("+"|"-") MulExpr } instead of
      AddExpr = AddExpr "+" MulExpr, which a top-down parser would loop on forever). Precedence comes from the chain of levels: a lower rule binds tighter.
      SLR(1) and LR(1) are bottom-up methods that need generated tables (LR items, ACTION/GOTO); they accept more grammars, but this grammar does not
      need them, and a hand-written recursive-descent parser gives clearer error messages.`) +
      Table(["Non-terminal", "FIRST", "FOLLOW"], Language.first_follow.map(Row => [Escape(Row.symbol), Escape(Row.first), Escape(Row.follow)]));
  }),

  // Phase 2 ------------------------------------------------------------------------------------
  "phase2/Tokens": (View, Result) => {
    const Tokens = Require(Result.tokens);
    const Kinds = {};
    Tokens.forEach(Token => { Kinds[Token.kind] = (Kinds[Token.kind] || 0) + 1; });
    View.innerHTML = Explain(`The <b>lexer</b> read the source one character at a time, skipped spaces and comments, and grouped the rest into
      <b>${Tokens.length}</b> tokens. Keywords like <code>agar</code> and <code>meindalo</code> are recognised as words; two-character operators
      (<code>&lt;=</code>, <code>&amp;&amp;</code>, <code>++</code>) are tried before one-character ones (longest match). Click a token to see it in the editor.`) +
      `<div class="Stats">${Object.entries(Kinds).sort((A, B) => B[1] - A[1]).slice(0, 10).map(([Kind, Count]) => StatBox(Count, Kind)).join("")}</div>` +
      Table(["#", "Kind", "Lexeme", "Line:col", "Value"], Tokens.map((Token, Index) =>
        [Index, Escape(Token.kind), Escape(Token.lexeme), Token.line + ":" + Token.column, Escape(JSON.stringify(Token.value))]),
        Index => `class="Clickable" data-token="${Index}"`);
  },
  "phase2/Parse tree": (View, Result) => {
    const Tree = Require(Result.parse_tree);
    const Holder = document.createElement("div");
    View.innerHTML = Explain(`The <b>parse tree</b> (concrete syntax tree) records every grammar rule the recursive-descent parser entered
      (blue) and every token it consumed (gold), in order: this is the derivation of the program from <code>Program</code>.` +
      (Result.parse_tree_rules ? ` ${Result.parse_tree_rules} rule nodes.` : "") +
      (Result.error && Result.error.phase === "phase2" ? " <b>The parse stopped with an error; this is the part it had built.</b>" : ""));
    View.appendChild(Holder);
    DrawTree(Holder, ParseTreeToNodes(Tree));
  },
  "phase2/AST": (View, Result) => {
    const Holder = document.createElement("div");
    View.innerHTML = Explain(`The <b>abstract syntax tree</b> is what the parser hands on: only the parts later phases need (no brackets,
      semicolons or single-child chains like OrExpr &rarr; AndExpr &rarr; ... &rarr; Primary). Each Block got a scope ID.`);
    View.appendChild(Holder);
    DrawTree(Holder, AstToNodes(Require(Result.ast_from_parser)));
  },
  "phase2/AST (JSON)": (View, Result) => {
    View.innerHTML = Explain("The same tree as JSON (before semantic analysis), as the parser built it.") + Code(JSON.stringify(Require(Result.ast_from_parser), null, 2));
  },

  // Phase 3 ------------------------------------------------------------------------------------
  "phase3/Symbol table": (View, Result) => {
    const Symbols = Require(Result.symbols);
    View.innerHTML = Explain(`The <b>semantic analyzer</b> walked the AST, created one symbol per declaration and checked every use.
      Variables are later addressed by their symbol ID, so two variables with the same name in different blocks never clash.`) +
      Table(["Symbol", "Name", "Type", "Scope", "Declared at", "Uses"], Symbols.map(Symbol =>
        [Escape(Symbol.symbol_id), Escape(Symbol.name), Escape(Symbol.datatype), Escape(Symbol.scope_id),
         Escape(JSON.stringify(Symbol.declared_at)), Symbol.uses]));
  },
  "phase3/Scopes": (View, Result) => {
    const Scopes = Require(Result.scopes);
    View.innerHTML = Explain("Every Block opens a scope. A name declared in an inner scope hides the same name from an outer one.") +
      Table(["Scope", "Parent", "Depth", "Declares"], Scopes.map(Scope => [Escape(Scope.scope_id), Escape(Scope.parent || "-"), Scope.depth,
        Escape((Result.symbols || []).filter(Symbol => Symbol.scope_id === Scope.scope_id).map(Symbol => Symbol.name + " (" + Symbol.symbol_id + ")").join(", "))]));
  },
  "phase3/Checks made": (View, Result) => {
    const Log = Require(Result.check_log);
    View.innerHTML = Explain(`Every decision the type checker made, in order (${Log.length} checks). Click a row to see the code it is about.`) +
      Table(["Line:col", "Check", "Result"], Log.map(Entry => [Entry.line + ":" + Entry.column, Escape(Entry.check), Escape(Entry.result)]),
        Index => `class="Clickable" data-check="${Index}"`);
  },
  "phase3/Annotated AST": (View, Result) => {
    const Holder = document.createElement("div");
    View.innerHTML = Explain("The AST after Phase 3: every expression carries its datatype and every variable its symbol ID (shown under each node).");
    View.appendChild(Holder);
    DrawTree(Holder, AstToNodes(Require(Result.ast)));
  },

  // Phase 4 ------------------------------------------------------------------------------------
  "phase4/IR -O0 (plain)": (View, Result) => IrView(View, Result, 0,
    "Phase 4 part 1 turns the AST into instructions for a stack machine, children first (postfix order). Jumps are emitted with a label and " +
    "<b>backpatched</b> once the label's position is known. <code>&amp;&amp;</code> and <code>||</code> are compiled with jumps, so the right side is skipped " +
    "when the left side decides the answer. A verifier then checks every path: no stack underflow, jumps inside the program, HALT at depth 0."),
  "phase4/IR -O1 (optimized)": (View, Result) => IrView(View, Result, 1,
    "Phase 4 part 2: constant folding and algebraic identities on the AST, conditions compiled straight into jumps, then a peephole pass " +
    "(jump threading, jumps to the next instruction, unreachable code, unused declarations)."),
  "phase4/Optimizations": (View, Result) => {
    const Level = Require(Result.ir).levels[1], Report = Level.report, Stats = Report.phase4;
    const Rows = Phase4Optimizations.map((Item, Index) => {
      const Count = Item.Key ? Stats[Item.Key] || 0 : null;
      const Done = Count === null ? `<span class="Pill">every condition</span>` : Count ? `<b class="Hit">${Count}&times;</b>` : `<span class="Muted">0</span>`;
      return [String(Index + 1), `<b>${Escape(Item.Name)}</b><br><span class="Muted">${Escape(Item.Pass)}</span>`,
        Escape(Item.Text), `<code>${Escape(Item.Example)}</code>`, Done];
    });
    View.innerHTML = Explain("Every optimization Phase 4 can do (the <b>-O1</b> level), with how many times it fired on <b>" + Escape(Result.file) +
      "</b>. Pass 1 works on the AST, pass 2 is the jump-based code generator, pass 3 is the peephole pass, repeated until nothing changes. " +
      "The verifier then re-checks the stack on every path.") +
      `<div class="Stats">${StatBox(Report.sizes.plain, "instructions at -O0")}${StatBox(Report.sizes.phase4, "instructions at -O1")}
       ${StatBox(Report.sizes.plain - Report.sizes.phase4, "instructions saved")}${StatBox(Report.max_stack.plain + " → " + Level.max_stack, "max stack depth")}</div>` +
      `<div class="OptTable">${Table(["#", "Optimization", "What it does", "Example", "In this program"], Rows)}</div>`;
  },
  "phase4/Backpatching": (View, Result) => {
    const Data = Require(Result.backpatching);
    const Section = (Title, Part) => {
      const Forward = Part.patches.filter(Patch => Patch.direction === "forward").length;
      return `<h3>${Title}</h3><div class="Stats">${StatBox(Part.labels.length, "labels made")}${StatBox(Part.patches.length, "jumps patched")}
        ${StatBox(Forward, "forward (target not known yet)")}${StatBox(Part.patches.length - Forward, "backward (loop back to the top)")}</div>` +
        (Part.patches.length ? Table(["Jump at pc", "Instruction", "Waiting for label", "Patched target", "Direction", "Source line"],
          Part.patches.map(Patch => [String(Patch.pc), Escape(Patch.op), Escape(Patch.label),
            `<b>${Patch.target}</b>`, Patch.direction === "forward" ? "forward &darr;" : "backward &uarr;", String(Patch.line)]),
          Index => `class="Clickable" data-line="${Part.patches[Index].line}"`) : `<p class="Muted">This program has no jumps (no agar, jab tak, && or ||).</p>`) +
        `<details><summary>Label table (${Part.labels.length})</summary>${Table(["Label", "Placed at pc"], Part.labels.map(Label => [Escape(Label.name), String(Label.pc)]))}</details>`;
    };
    View.innerHTML = Explain("When the generator reaches an <code>agar</code>, <code>jab tak</code>, <code>&amp;&amp;</code> or <code>||</code> it has to jump " +
      "to code it has not written yet, so it does not know the address. It emits the jump with an empty target, remembers " +
      "<i>(instruction, label)</i> in a patch list, and places the label when it reaches that point. At the end <b>Backpatch()</b> walks the list " +
      "and writes each label's pc into its jump. A loop's jump back to the top is <i>backward</i>: its label is already placed, and it goes through the same list.") +
      Section("-O0: plain code generator (matches the IR -O0 listing)", Data.O0) +
      Section("-O1: jump-based condition code, before the peephole pass renumbers it", Data.O1) +
      `<details><summary>-O1 code before the peephole pass</summary>${Code(Data.O1.listing)}</details>`;
  },
  "phase4/Instruction set": View => {
    View.innerHTML = Explain("The stack machine the IR is written for (citu-vm-v1, and the v2 superinstructions used at -O3).") + Table(["Stack", "Instruction", "Meaning"], [
      ["0 &rarr; 0", "DECL x, type", "create the variable (0 / false)"], ["0 &rarr; 0", "INPUT x, type", "read a value into x"],
      ["0 &rarr; 1", "PUSH_INT n / PUSH_BOOL b", "push a constant"], ["0 &rarr; 1", "LOAD x", "push the value of x"],
      ["2 &rarr; 1", "ADD SUB MUL DIV MOD LT LE GT GE EQ NE", "binary operators"], ["1 &rarr; 1", "NEG NOT", "unary operators"],
      ["1 &rarr; 0", "PRINT type", "print the top of the stack"], ["0 &rarr; 0", "PRINT_STR text", "print a string"],
      ["0 &rarr; 0", "INC x / DEC x", "x++ / x--"], ["1 &rarr; 0", "STORE x", "x meindalo value"],
      ["0 &rarr; 0", "JUMP t", "go to t"], ["1 &rarr; 0", "JUMP_IF_FALSE t", "pop; go to t when false"], ["0 &rarr; 0", "HALT", "end"],
      ["1 &rarr; 1", "ADD_I c ... NE_I c", "v2: right operand built in"], ["2 &rarr; 0", "JUMP_UNLESS cmp, t", "v2: compare and branch"],
      ["1 &rarr; 0", "JUMP_UNLESS_I cmp, c, t", "v2: compare with a constant and branch"], ["1 &rarr; 0", "JUMP_IF_TRUE t", "v2: NOT + JUMP_IF_FALSE"],
      ["0 &rarr; 0", "PRINT_VAR x, type", "v2: LOAD + PRINT"], ["0 &rarr; 0", "ADD_TO x, n", "v2: a run of ++ / --"], ["1 &rarr; 2", "DUP", "v2: copy the top"]]);
  },

  // Phase 5 ------------------------------------------------------------------------------------
  "phase5/Stages": (View, Result) => {
    const Stages = Require(Result.ir).stages;
    View.innerHTML = Explain(`The code after each stage for the chosen level <b>-O${Result.level}</b>. Change the level at the top and run again to see fewer or more stages.`) +
      `<div class="Columns">${Stages.map(Stage => `<div><h3>${Escape(Stage.name)} · ${Stage.size} instructions</h3>${Code(Stage.listing)}</div>`).join("")}</div>`;
  },
  "phase5/Control-flow graph": (View, Result) => {
    const Cfg = Require(Result.cfg);
    View.innerHTML = Explain(`Optimizer 1 splits the code into <b>basic blocks</b> (straight runs entered only at the top) and joins them into a
      <b>control-flow graph</b>. Under each block: <b>in</b> = variables known to hold one constant on every path into the block (forward data-flow,
      constant propagation; NAC = not a constant), <b>live</b> = variables whose current value is still read later (backward data-flow, liveness).
      Green arrows go forward, yellow arrows go back (loops). Drawn for: ${Escape(Cfg.stage)}.`);
    const Holder = document.createElement("div");
    View.appendChild(Holder);
    DrawCfg(Holder, Cfg.blocks, Cfg.constants, Cfg.liveness);
  },
  "phase5/Optimizer reports": (View, Result) => {
    const Level = Require(Result.ir).levels[Result.level];
    const Report = Level.report;
    if (!Report) { View.innerHTML = Explain("-O0 does not optimize, so there is no report. Pick -O1 to -O3 at the top."); return; }
    const Section = (Title, Stats) => Stats ? `<div class="Card"><h3>${Title}</h3>${Table(["What", "How many"],
      Object.entries(Stats).map(([Key, Value]) => [Escape(Key.replace(/_/g, " ")), Value]))}</div>` : "";
    View.innerHTML = `<div class="Stats">${StatBox(Report.instructions_before, "instructions before")}${StatBox(Report.instructions_after, "instructions after")}
      ${StatBox(Report.max_stack.plain, "max stack before")}${StatBox(Report.max_stack.final, "max stack after")}</div>
      <div class="Columns">${Section("Phase 4 part 2", Report.phase4)}${Section("Optimizer 1 (machine-independent)", Report.optimizer1)}
      ${Section("Optimizer 2 (machine-dependent)", Report.optimizer2)}</div>`;
  },
  "phase5/Levels compared": (View, Result) => {
    const Levels = Require(Result.ir).levels;
    const Largest = Math.max(...Levels.map(Level => Level.size));
    View.innerHTML = Explain("The same program at every optimization level.") +
      Table(["Level", "Instruction set", "Instructions", "", "Max stack"], Levels.map(Level => [
        "-O" + Level.level, Level.format, Level.size, `<div class="Bar" style="width:${Math.round(260 * Level.size / Largest)}px"></div>`, Level.max_stack])) +
      `<div class="Columns">${Levels.map(Level => `<div><h3>-O${Level.level} · ${Level.size} instructions</h3>${Code(Level.listing)}</div>`).join("")}</div>`;
  },

  // Phase 6 ------------------------------------------------------------------------------------
  "phase6/Assembly (.casm)": (View, Result) => {
    View.innerHTML = Explain(`<b>Instruction selection</b>: each IR instruction becomes one or more instructions of the real machine (CVM), which
      only has memory addresses, 32-bit words and system calls. Variables get 4 bytes each in <code>.bss</code>, strings go to <code>.rodata</code>,
      and print / input become calls to the runtime library. The comment on each line says which IR instruction it came from.`) +
      ListingWithAssembly(Require(Result.assembly));
  },
  "phase6/Object file (.cobj)": (View, Result) => {
    const Object_ = Require(Result.object);
    View.innerHTML = Explain(`The <b>assembler</b> made two passes: pass 1 gave every label an offset, pass 2 encoded the bytes. Addresses are
      not known yet, so every use of a symbol became a <b>relocation</b> for the linker to fill in.`) +
      `<div class="Stats">${StatBox(Object_.text_size + " B", ".text (code)")}${StatBox(Object_.rodata_size + " B", ".rodata (strings)")}
      ${StatBox(Object_.bss_size + " B", ".bss (variables)")}${StatBox(Object_.relocations.length, "relocations")}</div>` +
      `<div class="Columns"><div><h3>Symbols</h3>${Table(["Name", "Section", "Offset", "Binding"], Object_.symbols.map(Symbol =>
        [Escape(Symbol.name), Symbol.section, Symbol.value, Symbol.binding]))}</div>
      <div><h3>Relocations</h3>${Table(["Section", "Offset", "Symbol", "Addend"], Object_.relocations.map(Fix =>
        [Fix.section, Fix.offset, Escape(Fix.symbol), Fix.addend]))}</div></div><h3>objdump</h3>` + Code(Result.object_dump);
  },
  "phase6/Runtime library": (View, Result) => {
    View.innerHTML = Explain("crt0 (the start-up code that calls main and exits) and libcitu.clib (print, input, panic), assembled from phase6/runtime/*.casm.") +
      Code(Require(Result.runtime_dump));
  },
  "phase6/Link map": (View, Result) => {
    const Link = Require(Result.link);
    View.innerHTML = Explain(`The <b>linker</b> took crt0 and the program, pulled in only the library members that were needed, laid the sections
      out from address 0x1000 and applied ${Link.relocations} relocations.`) +
      `<div class="Stats">${StatBox(Link.modules, "modules linked")}${StatBox(Link.text + " B", "text")}${StatBox(Link.rodata + " B", "rodata")}
      ${StatBox(Link.bss + " B", "bss")}${StatBox(Link.entry, "entry (_start)")}</div>` +
      (Link.pulled.length ? Table(["Library member", "For symbol", "Needed by"], Link.pulled.map(Item => [Escape(Item.member), Escape(Item.symbol), Escape(Item.needed_by)])) : "") +
      Code(Result.link_map);
  },
  "phase6/Executable (.cxe)": (View, Result) => {
    View.innerHTML = Explain("The finished executable: header with a crc32, three segments and the symbol table, with the linked code disassembled.") +
      Code(Require(Result.executable_dump));
  },

  // Run ------------------------------------------------------------------------------------------
  "run/Output": (View, Result) => {
    const Run = Require(Result.run);
    View.innerHTML = Explain(`The executable ran on the Citu Virtual Machine with the input from the left sidebar. Exit status <b>${Run.status}</b>.`) +
      `<div class="Output">${Escape(Run.stdout)}<span class="Err">${Escape(Run.stderr)}</span></div>`;
  },

  // Files ----------------------------------------------------------------------------------------
  "files/All files": (View, Result) => {
    const Files = Require(Result.files);
    View.innerHTML = Explain(`Every file the compiler wrote for this run (in workspace/${Files.length ? Escape(Files[0].path.split("/").slice(0, 2).join("/")) : "build"}).`) +
      `<div class="FileRow"><div class="FileListing">${Table(["File", "Size"], Files.map(File => [Escape(File.path.split("/").pop()), File.size + " B"]),
        Index => `class="Clickable" data-file="${Index}"`)}</div><div class="FileContent" id="FileContent"></div></div>`;
    ShowGeneratedFile(0);
  },
};

function ShowGeneratedFile(Index) {
  const File = State.Result.files[Index];
  const Box = Element("FileContent");
  if (!File || !Box) return;
  let Body = File.content;
  if (File.kind === "json") { try { Body = JSON.stringify(JSON.parse(File.content), null, 2); } catch (_) { } }
  Box.innerHTML = `<h3>${Escape(File.path)} · ${File.size} bytes</h3>` + (File.dump ? Code(File.dump) + "<h3>Raw bytes</h3>" : "") + Code(Body);
}

function IrView(View, Result, Level, Text) {
  const Data = Require(Result.ir).levels[Level];
  View.innerHTML = Explain(Text) + `<div class="Stats">${StatBox(Data.size, "instructions")}${StatBox(Data.max_stack, "max stack depth")}
    ${StatBox(Data.format, "instruction set")}</div>` + Code(Data.listing);
}

async function WithLanguage(View, Draw) {
  if (!State.Language) State.Language = await Api("/api/language");
  Draw(State.Language);
}

// ---- wiring --------------------------------------------------------------------------------------
function Wire() {
  const Editor = Element("Editor");
  Editor.addEventListener("input", () => { State.Dirty = true; Element("CurrentFile").textContent = State.CurrentName + " ●"; RefreshEditor(); });
  Editor.addEventListener("scroll", SyncScroll);
  Editor.addEventListener("keydown", Event => {
    if (Event.key === "Tab") {
      Event.preventDefault();
      const Start = Editor.selectionStart;
      Editor.setRangeText("    ", Start, Editor.selectionEnd, "end");
      Editor.dispatchEvent(new Event("input"));
    }
  });
  document.addEventListener("keydown", Event => {
    if ((Event.ctrlKey || Event.metaKey) && Event.key === "Enter") { Event.preventDefault(); RunAll(); }
    if ((Event.ctrlKey || Event.metaKey) && Event.key.toLowerCase() === "s") { Event.preventDefault(); SaveFile(); }
    if (Event.key === "Escape") Element("SourceOverlay").hidden = true;
  });
  Element("RunButton").onclick = RunAll;
  Element("SaveButton").onclick = SaveFile;
  Element("NewFileButton").onclick = NewFile;
  Element("RenameFileButton").onclick = RenameFile;
  Element("DeleteFileButton").onclick = DeleteFile;
  Element("ViewerClose").onclick = () => { Element("SourceOverlay").hidden = true; };
  Element("SourceOverlay").onclick = Event => { if (Event.target.id === "SourceOverlay") Element("SourceOverlay").hidden = true; };
  Element("FileList").onclick = Event => { const Item = Event.target.closest("li"); if (Item) OpenFile(Item.dataset.name); };
  Element("SourceTree").onclick = Event => {
    const Item = Event.target.closest("li");
    if (Item) return ShowSource(Item.dataset.path);
    const Head = Event.target.closest(".FolderHead");
    if (Head) {
      const Folder = Head.parentElement;
      Folder.classList.toggle("Closed");
      Head.querySelector(".Caret").innerHTML = Folder.classList.contains("Closed") ? "&#9656;" : "&#9662;";
    }
  };
  Element("Pipeline").onclick = Event => {
    const Stage = Event.target.closest(".Stage");
    if (!Stage) return;
    State.Phase = Stage.dataset.phase;
    State.Tab = null;
    RenderPipeline();
    RenderPhase();
  };
  Element("ErrorBanner").onclick = Event => {
    const Error_ = State.Result && State.Result.error;
    if (Event.target.id === "JumpToError" && Error_ && Error_.line) SelectInEditor(Error_.line, Error_.column, 1);
  };
  Element("SubTabs").onclick = Event => { if (Event.target.dataset.tab) { State.Tab = Event.target.dataset.tab; RenderPhase(); } };
  Element("PhaseView").onclick = Event => {
    const Row = Event.target.closest("tr");
    if (!Row) return;
    if (Row.dataset.token !== undefined) {
      const Token = State.Result.tokens[Number(Row.dataset.token)];
      SelectInEditor(Token.line, Token.column, Math.max(1, [...Token.lexeme].length));
    } else if (Row.dataset.check !== undefined) {
      const Entry = State.Result.check_log[Number(Row.dataset.check)];
      SelectInEditor(Entry.line, Entry.column, 1);
    } else if (Row.dataset.line !== undefined) {
      SelectInEditor(Number(Row.dataset.line), 1, 1);
    } else if (Row.dataset.file !== undefined) {
      ShowGeneratedFile(Number(Row.dataset.file));
    }
  };
}

Wire();
// #run&phase=phase2&tab=Parse tree  opens the first example, runs it and shows that view (handy for demos)
LoadFiles().then(async () => {
  const First = State.Files.find(File => File.name === "00_all_grammar.citu");
  if (First) await OpenFile(First.name);
  const Hash = new URLSearchParams(location.hash.slice(1));
  if (Hash.has("run")) {
    await RunAll();
    if (Hash.get("phase")) { State.Phase = Hash.get("phase"); State.Tab = Hash.get("tab"); RenderPipeline(); RenderPhase(); }
  }
});
LoadSources();
RenderPipeline();
