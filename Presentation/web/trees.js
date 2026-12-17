// =============================================================================
// Ide/web/trees.js  -  drawing trees (parse tree, AST) and the CFG as SVG
// =============================================================================
// Layout: leaves are placed left to right, each parent is centred over its
// children ("tidy tree"). Drag to pan, mouse wheel to zoom, click a node to
// fold or unfold it.
// =============================================================================
"use strict";

const SvgSpace = "http://www.w3.org/2000/svg";

function MakeSvg(Tag, Attributes) {
  const Element = document.createElementNS(SvgSpace, Tag);
  for (const Key in Attributes) Element.setAttribute(Key, Attributes[Key]);
  return Element;
}

// ---- converting compiler JSON into {Label, Sub, Kind, Children} ----------------------------
function ParseTreeToNodes(Node) {
  if (Node.token !== undefined)
    return { Label: Node.text === "" ? Node.token : Node.text, Sub: Node.token + "  " + Node.line + ":" + Node.column, Kind: "NodeToken", Children: [] };
  return { Label: Node.rule, Sub: "", Kind: "NodeRule", Children: (Node.children || []).map(ParseTreeToNodes) };
}

const AstChildKeys = ["condition", "init", "value", "body", "statements", "then", "otherwise", "operand", "left", "right"];

function AstToNodes(Node, Edge) {
  if (Array.isArray(Node)) return Node.map(Item => AstToNodes(Item, Edge));
  const Details = [];
  if (Node.name !== undefined) Details.push(Node.name);
  if (Node.op !== undefined) Details.push(Node.op);
  if (Node.value !== undefined && typeof Node.value !== "object") Details.push(JSON.stringify(Node.value));
  const Sub = [Node.datatype, Node.symbol_id, Node.scope_id, Edge].filter(Boolean).join(" · ");
  const Children = [];
  for (const Key of AstChildKeys) {
    const Value = Node[Key];
    if (Value === null || Value === undefined || typeof Value !== "object") continue;
    if (Array.isArray(Value)) Value.forEach(Item => Children.push(AstToNodes(Item, Key === "statements" ? "" : Key)));
    else Children.push(AstToNodes(Value, Key === "body" ? "" : Key));
  }
  return { Label: Node.kind + (Details.length ? " " + Details.join(" ") : ""), Sub, Kind: "NodeAst", Children };
}

// ---- tidy layout ------------------------------------------------------------------------------
const LevelGap = 58, SiblingGap = 12, CharWidth = 6.8;

function NodeWidth(Node) {
  return Math.max(36, Math.max(Node.Label.length, (Node.Sub || "").length * 0.92) * CharWidth + 16);
}

function LayoutTree(Root) {
  let NextX = 0;
  function Place(Node, Depth) {
    Node.Width = NodeWidth(Node);
    Node.Y = Depth * LevelGap;
    const Visible = Node.Collapsed ? [] : Node.Children;
    if (!Visible.length) {
      Node.X = NextX + Node.Width / 2;
      NextX += Node.Width + SiblingGap;
      return;
    }
    const StartX = NextX;
    Visible.forEach(Child => Place(Child, Depth + 1));
    Node.X = (Visible[0].X + Visible[Visible.length - 1].X) / 2;
    // a parent wider than its children must not overlap the subtree on its left
    const Overlap = StartX - (Node.X - Node.Width / 2);
    if (Overlap > 0) {
      (function Shift(Item) { Item.X += Overlap; if (!Item.Collapsed) Item.Children.forEach(Shift); })(Node);
      NextX += Overlap;
    }
    NextX = Math.max(NextX, Node.X + Node.Width / 2 + SiblingGap);
  }
  Place(Root, 0);
}

function CountNodes(Node) { return 1 + Node.Children.reduce((Sum, Child) => Sum + CountNodes(Child), 0); }

// ---- an interactive tree view in Container ------------------------------------------------------
function DrawTree(Container, Root, Options = {}) {
  Container.innerHTML = "";
  const Tools = document.createElement("div");
  Tools.className = "TreeTools";
  Tools.innerHTML = `<button data-do="fit">Fit</button><button data-do="in">+</button><button data-do="out">&minus;</button>
    <button data-do="expand">Unfold all</button><button data-do="collapse">Fold to depth 3</button>
    <span>${CountNodes(Root)} nodes · drag to move · wheel to zoom · click a node to fold it</span>`;
  const Box = document.createElement("div");
  Box.className = "TreeBox" + (Options.Tall ? " CfgBox" : "");
  Container.append(Tools, Box);
  const Svg = MakeSvg("svg", {});
  const Scene = MakeSvg("g", {});
  Svg.appendChild(Scene);
  Box.appendChild(Svg);
  let View = { X: 20, Y: 20, Scale: 1 };

  function Apply() { Scene.setAttribute("transform", `translate(${View.X},${View.Y}) scale(${View.Scale})`); }

  function Render() {
    LayoutTree(Root);
    Scene.innerHTML = "";
    const Edges = MakeSvg("g", {}), Nodes = MakeSvg("g", {});
    Scene.append(Edges, Nodes);
    (function Walk(Node) {
      const Group = MakeSvg("g", { class: "Node " + Node.Kind + (Node.Collapsed ? " NodeCollapsed" : "") });
      const Height = Node.Sub ? 32 : 22;
      Group.appendChild(MakeSvg("rect", { x: Node.X - Node.Width / 2, y: Node.Y, width: Node.Width, height: Height, rx: 5 }));
      const Text = MakeSvg("text", { x: Node.X, y: Node.Y + 15, "text-anchor": "middle" });
      Text.textContent = Node.Label;
      Group.appendChild(Text);
      if (Node.Sub) {
        const Sub = MakeSvg("text", { x: Node.X, y: Node.Y + 27, "text-anchor": "middle", class: "Sub" });
        Sub.textContent = Node.Sub;
        Group.appendChild(Sub);
      }
      if (Node.Children.length) Group.addEventListener("click", Event => { Event.stopPropagation(); Node.Collapsed = !Node.Collapsed; Render(); });
      Nodes.appendChild(Group);
      if (Node.Collapsed) return;
      for (const Child of Node.Children) {
        const FromY = Node.Y + Height, ToY = Child.Y, MidY = (FromY + ToY) / 2;
        Edges.appendChild(MakeSvg("path", { class: "Edge", d: `M${Node.X},${FromY} C${Node.X},${MidY} ${Child.X},${MidY} ${Child.X},${ToY}` }));
        Walk(Child);
      }
    })(Root);
    Apply();
  }

  function Fit() {
    const Bounds = Scene.getBBox();
    const Width = Box.clientWidth || 800, Height = Box.clientHeight || 500;
    View.Scale = Math.min(1.4, Math.max(0.08, Math.min(Width / (Bounds.width + 40), Height / (Bounds.height + 40))));
    View.X = (Width - Bounds.width * View.Scale) / 2 - Bounds.x * View.Scale;
    View.Y = 16 - Bounds.y * View.Scale;
    Apply();
  }

  function SetAll(Node, Folded, Depth, Limit) {
    Node.Collapsed = Folded && Depth >= Limit && Node.Children.length > 0;
    Node.Children.forEach(Child => SetAll(Child, Folded, Depth + 1, Limit));
  }

  Tools.addEventListener("click", Event => {
    const Action = Event.target.dataset.do;
    if (Action === "fit") Fit();
    if (Action === "in") { View.Scale *= 1.25; Apply(); }
    if (Action === "out") { View.Scale /= 1.25; Apply(); }
    if (Action === "expand") { SetAll(Root, false, 0, 0); Render(); Fit(); }
    if (Action === "collapse") { SetAll(Root, true, 0, 3); Render(); Fit(); }
  });
  let Drag = null;
  Box.addEventListener("mousedown", Event => { Drag = { X: Event.clientX - View.X, Y: Event.clientY - View.Y }; });
  window.addEventListener("mouseup", () => { Drag = null; });
  Box.addEventListener("mousemove", Event => { if (Drag) { View.X = Event.clientX - Drag.X; View.Y = Event.clientY - Drag.Y; Apply(); } });
  Box.addEventListener("wheel", Event => {
    Event.preventDefault();
    const Rect = Box.getBoundingClientRect(), Factor = Event.deltaY < 0 ? 1.12 : 1 / 1.12;
    const MouseX = Event.clientX - Rect.left, MouseY = Event.clientY - Rect.top;
    View.X = MouseX - (MouseX - View.X) * Factor;
    View.Y = MouseY - (MouseY - View.Y) * Factor;
    View.Scale *= Factor;
    Apply();
  }, { passive: false });

  // start readable: normal size, the root at the top centre (Fit shows everything)
  function FocusRoot() {
    View.Scale = 0.9;
    View.X = (Box.clientWidth || 800) / 2 - Root.X * View.Scale;
    View.Y = 16;
    Apply();
  }
  if (CountNodes(Root) > 400) SetAll(Root, true, 0, 4);
  Render();
  requestAnimationFrame(FocusRoot);
}

// ---- the control-flow graph: blocks top to bottom, jumps drawn on the right ----------------------
function DrawCfg(Container, Cfg, ConstantsByBlock, LiveByBlock) {
  Container.innerHTML = "";
  const Box = document.createElement("div");
  Box.className = "TreeBox CfgBox";
  Container.appendChild(Box);
  const Svg = MakeSvg("svg", {});
  const Scene = MakeSvg("g", {});
  Svg.appendChild(Scene);
  Box.appendChild(Svg);
  const LineHeight = 15, Width = 430, Left = 30;
  const Tops = [];
  let Y = 10;
  Cfg.forEach((Block, Index) => {
    const Facts = ConstantsByBlock[Index] || {};
    const Known = Object.entries(Facts.facts || {}).map(([Name, Value]) => `${Name}=${Value}`).join(" ");
    const Live = ((LiveByBlock[Index] || {}).live_in || []).join(" ");
    const Lines = [`B${Block.block}   pc ${Block.first_pc}..${Block.last_pc}` + (Facts.reachable === false ? "   (unreachable)" : ""),
      "in: " + (Known || "-"), "live: " + (Live || "-")]
      .concat(Block.instructions.map(Instruction => `${String(Instruction.pc).padStart(3)}  ${Instruction.op} ${InstructionArguments(Instruction)}`));
    const Height = Lines.length * LineHeight + 10;
    Tops.push({ Top: Y, Bottom: Y + Height });
    Scene.appendChild(MakeSvg("rect", { x: Left, y: Y, width: Width, height: Height, rx: 6, fill: "#1d2733", stroke: "#3b6a7a" }));
    Lines.forEach((Text, LineIndex) => {
      const Element = MakeSvg("text", { x: Left + 8, y: Y + 15 + LineIndex * LineHeight, class: LineIndex === 0 ? "" : LineIndex < 3 ? "Sub" : "" });
      Element.textContent = Text;
      Scene.appendChild(Element);
    });
    Y += Height + 34;
  });
  Scene.insertBefore(MakeSvg("defs", {}), Scene.firstChild).innerHTML =
    '<marker id="Arrow" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" orient="auto"><path d="M0,0L10,5L0,10z" fill="#4fb3a9"/></marker>';
  let Lane = 0;
  Cfg.forEach((Block, Index) => {
    for (const Next of Block.successors) {
      const From = Tops[Index], To = Tops[Next];
      if (Next === Index + 1) {
        Scene.appendChild(MakeSvg("path", { class: "Edge", d: `M${Left + 60},${From.Bottom} L${Left + 60},${To.Top}`, "marker-end": "url(#Arrow)", stroke: "#4fb3a9" }));
      } else {
        Lane += 1;
        const X = Left + Width + 16 + (Lane % 8) * 14;
        const StartY = From.Bottom - 8, EndY = To.Top + 10;
        Scene.appendChild(MakeSvg("path", { class: "Edge", d: `M${Left + Width},${StartY} L${X},${StartY} L${X},${EndY} L${Left + Width},${EndY}`,
          "marker-end": "url(#Arrow)", stroke: Next <= Index ? "#e2b450" : "#4fb3a9" }));
      }
    }
  });
  let View = { X: 10, Y: 10, Scale: 1 }, Drag = null;
  const Apply = () => Scene.setAttribute("transform", `translate(${View.X},${View.Y}) scale(${View.Scale})`);
  Box.addEventListener("mousedown", Event => { Drag = { X: Event.clientX - View.X, Y: Event.clientY - View.Y }; });
  window.addEventListener("mouseup", () => { Drag = null; });
  Box.addEventListener("mousemove", Event => { if (Drag) { View.X = Event.clientX - Drag.X; View.Y = Event.clientY - Drag.Y; Apply(); } });
  Box.addEventListener("wheel", Event => { Event.preventDefault(); View.Y -= Event.deltaY; Apply(); }, { passive: false });
  Apply();
}

function InstructionArguments(Instruction) {
  const Parts = [];
  for (const Key of ["symbol", "name", "datatype", "cmp", "value", "amount", "text", "target"]) {
    if (!(Key in Instruction)) continue;
    const Value = Instruction[Key];
    if (Key === "text") Parts.push(JSON.stringify(Value));
    else if (Key === "target") Parts.push("-> " + Value);
    else Parts.push(String(Value));
  }
  return Parts.join(" ");
}
