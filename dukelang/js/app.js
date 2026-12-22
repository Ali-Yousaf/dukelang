/* ================================================================
   app.js -- DukeLang Minimal Playground Controller
   ================================================================ */

(function (root) {
  const DukeLang = root.DukeLang;

  const DEFAULT_CODE = `duke {
    say "Hello from DukeLang!";

    num x = 1;
    loop (x <= 5) {
        when (x == 3) {
            say "halfway there";
        } else {
            say x;
        }
        x = x + 1;
    }

    for (num i = 1; i <= 3; i = i + 1) {
        say i * 10;
    }
}`;

  // DOM
  const codeInput = document.getElementById("codeInput");
  const codeHighlight = document.getElementById("codeHighlight");
  const codeHighlightContent = document.getElementById("codeHighlightContent");
  const lineNumbers = document.getElementById("lineNumbers");

  const runBtn = document.getElementById("runBtn");
  const clearBtn = document.getElementById("clearBtn");
  const statusText = document.getElementById("statusText");
  const outputBody = document.getElementById("outputBody");

  const askPromptForm = document.getElementById("askPromptForm");
  const askPromptLabel = document.getElementById("askPromptLabel");
  const askPromptField = document.getElementById("askPromptField");

  const tacOutput = document.getElementById("tacOutput");
  const symTableBody = document.querySelector("#symTable tbody");
  const memTableBody = document.querySelector("#memTable tbody");
  const tokenTableBody = document.querySelector("#tokenTable tbody");

  const ptabs = Array.from(document.querySelectorAll(".ptab"));
  const ppanels = Array.from(document.querySelectorAll(".ppanel"));

  let vm = null;
  let errorLineNumber = null;

  // ---------------- Syntax Highlighting ----------------

  function escapeHtml(str) {
    return str
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;");
  }

  function highlightDukeLang(code) {
    const pattern =
      /(\/\/[^\n]*|\/\*[\s\S]*?\*\/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\bduke\b|\b(?:num|ch)\b|\b(?:when|else|loop|for|give)\b|\b(?:say|ask)\b|\b(?:true|false)\b|\b\d+\b|\b[A-Za-z_]\w*(?=\s*\())/g;

    let out = "";
    let lastIdx = 0;
    let match;

    while ((match = pattern.exec(code)) !== null) {
      if (match.index > lastIdx) {
        out += escapeHtml(code.slice(lastIdx, match.index));
      }
      const tok = match[0];
      let cls = "";

      if (tok.startsWith("//") || tok.startsWith("/*")) cls = "hl-comment";
      else if (tok.startsWith('"') || tok.startsWith("'")) cls = "hl-str";
      else if (tok === "duke") cls = "hl-entry";
      else if (tok === "num" || tok === "ch") cls = "hl-type";
      else if (
        tok === "when" ||
        tok === "else" ||
        tok === "loop" ||
        tok === "for" ||
        tok === "give"
      )
        cls = "hl-kw";
      else if (tok === "say" || tok === "ask") cls = "hl-io";
      else if (tok === "true" || tok === "false") cls = "hl-bool";
      else if (/^\d+$/.test(tok)) cls = "hl-num";
      else cls = "hl-fn";

      out += `<span class="${cls}">${escapeHtml(tok)}</span>`;
      lastIdx = pattern.lastIndex;
    }

    if (lastIdx < code.length) {
      out += escapeHtml(code.slice(lastIdx));
    }
    if (code.endsWith("\n")) out += " ";
    return out;
  }

  function updateEditorVisuals() {
    const src = codeInput.value;
    codeHighlightContent.innerHTML = highlightDukeLang(src);

    const lines = src.split("\n").length;
    let html = "";
    for (let i = 1; i <= lines; i++) {
      const cls = errorLineNumber === i ? " error-line" : "";
      html += `<div class="line-num${cls}">${i}</div>`;
    }
    lineNumbers.innerHTML = html;
    syncScroll();
  }

  function syncScroll() {
    codeHighlight.scrollTop = codeInput.scrollTop;
    codeHighlight.scrollLeft = codeInput.scrollLeft;
    lineNumbers.scrollTop = codeInput.scrollTop;
  }

  // ---------------- Output & Pipeline Rendering ----------------

  function setStatus(text, kind = "") {
    statusText.textContent = text;
    statusText.className = `output-status${kind ? " " + kind : ""}`;
  }

  function renderOutput(snap) {
    outputBody.innerHTML = "";
    if (!snap.consoleOutput.length) {
      outputBody.innerHTML = '<div class="out-placeholder">No output.</div>';
      return;
    }
    for (const item of snap.consoleOutput) {
      const div = document.createElement("div");
      div.className = `out-line${item.kind === "input" ? " is-input" : ""}`;
      div.textContent = item.kind === "input" ? `> ${item.text}` : item.text;
      outputBody.appendChild(div);
    }
    outputBody.scrollTop = outputBody.scrollHeight;
  }

  function appendError(msg) {
    const div = document.createElement("div");
    div.className = "out-line is-error";
    div.textContent = msg;
    outputBody.appendChild(div);
  }

  function renderPipeline(compiled, snap) {
    tacOutput.textContent = compiled.tac
      .map((line, i) => `${String(i + 1).padStart(3, " ")} | ${line}`)
      .join("\n");

    symTableBody.innerHTML = compiled.symbolTable
      .map(
        (s) =>
          `<tr><td>${escapeHtml(s.name)}</td><td>${escapeHtml(s.scope)}</td><td>${escapeHtml(
            s.dukeType
          )}</td><td>@${s.address}</td><td>${escapeHtml(s.initialValue)}</td></tr>`
      )
      .join("");

    memTableBody.innerHTML = snap.memoryRows
      .map(
        (r) =>
          `<tr><td>${escapeHtml(r.name)}</td><td>${escapeHtml(r.scope)}</td><td>${escapeHtml(
            r.dukeType
          )}</td><td>@${r.address}</td><td>${escapeHtml(r.currentValue)}</td></tr>`
      )
      .join("");

    tokenTableBody.innerHTML = compiled.tokens
      .map(
        (t) =>
          `<tr><td>${t.line}</td><td>${escapeHtml(t.type)}</td><td>${escapeHtml(
            t.lexeme
          )}</td><td>${escapeHtml(t.dfaPath)}</td></tr>`
      )
      .join("");
  }

  // ---------------- Run & Ask Input ----------------

  let lastCompiled = null;

  function showAskPrompt(info) {
    askPromptLabel.textContent = `ask ${info.varName} (${info.varType}):`;
    askPromptField.value = "";
    askPromptForm.classList.remove("hidden");
    askPromptField.focus();
  }

  function hideAskPrompt() {
    askPromptForm.classList.add("hidden");
  }

  function runCode() {
    hideAskPrompt();
    errorLineNumber = null;
    updateEditorVisuals();
    outputBody.innerHTML = "";

    const t0 = performance.now();
    try {
      const lexer = new DukeLang.Lexer(codeInput.value);
      const parser = new DukeLang.Parser(lexer);
      lastCompiled = parser.parseProgram();

      vm = new DukeLang.VirtualMachine(lastCompiled.symbolTable, lastCompiled.tac);
      vm.resetExecution([]);
      const snap = vm.runToPauseOrEnd();
      const elapsed = (performance.now() - t0).toFixed(1);

      renderOutput(snap);
      renderPipeline(lastCompiled, snap);

      if (snap.status === "WAITING_INPUT") {
        setStatus(`Waiting for input (${snap.waitingForInput.varName})`, "wait");
        showAskPrompt(snap.waitingForInput);
      } else {
        setStatus(`Done in ${elapsed}ms (${snap.stepsExecuted} VM steps)`, "ok");
      }
    } catch (err) {
      if (err instanceof DukeLang.CompileError) {
        errorLineNumber = err.line;
        updateEditorVisuals();
        setStatus(`${err.phase} Error`, "err");
        appendError(err.message);
      } else {
        setStatus("Runtime Error", "err");
        appendError(err.message || String(err));
      }
    }
  }

  askPromptForm.addEventListener("submit", (e) => {
    e.preventDefault();
    if (!vm || vm.status !== "WAITING_INPUT") return;
    const val = askPromptField.value.trim();
    if (!val) return;

    hideAskPrompt();
    vm.provideInput(val);

    try {
      const snap = vm.runToPauseOrEnd();
      renderOutput(snap);
      if (lastCompiled) renderPipeline(lastCompiled, snap);

      if (snap.status === "WAITING_INPUT") {
        setStatus(`Waiting for input (${snap.waitingForInput.varName})`, "wait");
        showAskPrompt(snap.waitingForInput);
      } else {
        setStatus(`Done (${snap.stepsExecuted} VM steps)`, "ok");
      }
    } catch (err) {
      setStatus("Runtime Error", "err");
      appendError(err.message || String(err));
    }
  });

  function clearOutput() {
    hideAskPrompt();
    errorLineNumber = null;
    updateEditorVisuals();
    outputBody.innerHTML = '<div class="out-placeholder">Click Run to execute your code.</div>';
    setStatus("Ready");
  }

  // ---------------- Events ----------------

  codeInput.addEventListener("input", () => {
    errorLineNumber = null;
    updateEditorVisuals();
  });

  codeInput.addEventListener("scroll", syncScroll);

  codeInput.addEventListener("keydown", (e) => {
    if (e.key === "Tab") {
      e.preventDefault();
      const s = codeInput.selectionStart;
      const end = codeInput.selectionEnd;
      codeInput.value = codeInput.value.slice(0, s) + "    " + codeInput.value.slice(end);
      codeInput.selectionStart = codeInput.selectionEnd = s + 4;
      updateEditorVisuals();
    }
    if ((e.ctrlKey || e.metaKey) && e.key === "Enter") {
      e.preventDefault();
      runCode();
    }
  });

  runBtn.addEventListener("click", runCode);
  clearBtn.addEventListener("click", clearOutput);

  ptabs.forEach((btn) => {
    btn.addEventListener("click", () => {
      const target = btn.dataset.ptab;
      ptabs.forEach((b) => {
        const match = b.dataset.ptab === target;
        b.classList.toggle("active", match);
        b.setAttribute("aria-selected", String(match));
      });
      ppanels.forEach((p) => {
        p.classList.toggle("active", p.id === `ppanel-${target}`);
      });
    });
  });

  // Boot
  codeInput.value = DEFAULT_CODE;
  updateEditorVisuals();
  runCode();
})(window);
