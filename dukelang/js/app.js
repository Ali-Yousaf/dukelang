/* ================================================================
   app.js -- Duke++ Minimal Playground Controller
   Includes VS Code-style auto-closing pairs, smart Enter/indent,
   and an IDE code formatter (Shift+Alt+F or Format button).
   ================================================================ */

(function (root) {
  const DukeLang = root.DukeLang;

  const DEFAULT_CODE = `duke {
    say "Hello from Duke++!";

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

  const INDENT = "    ";
  const PAIRS = {
    "{": "}",
    "(": ")",
    '"': '"',
    "'": "'",
  };
  const CLOSERS = new Set(["}", ")", '"', "'"]);

  // DOM
  const codeInput = document.getElementById("codeInput");
  const codeHighlight = document.getElementById("codeHighlight");
  const codeHighlightContent = document.getElementById("codeHighlightContent");
  const lineNumbers = document.getElementById("lineNumbers");

  const runBtn = document.getElementById("runBtn");
  const formatBtn = document.getElementById("formatBtn");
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
  let lastCompiled = null;
  let runFrameId = null;
  let isRunning = false;
  let runStartTime = 0;
  const MAX_RUN_MS = 2500;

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

  // ---------------- Duke++ IDE Code Formatter ----------------

  function formatLineCode(segment) {
    // Preserve string literals, char literals, and inline comments verbatim
    const placeholders = [];
    const masked = segment.replace(
      /(\/\/[^\n]*|\/\*[\s\S]*?\*\/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')/g,
      (m) => {
        const key = `__PH${placeholders.length}__`;
        placeholders.push(m);
        return key;
      }
    );

    let s = masked.trim().replace(/\s+/g, " ");
    if (!s) return "";

    // Normalize spacing around punctuation and operators
    s = s
      .replace(/\s*;\s*/g, "; ")
      .replace(/\s*,\s*/g, ", ")
      .replace(/\(\s+/g, "(")
      .replace(/\s+\)/g, ")")
      .replace(/\s*(==|!=|<=|>=)\s*/g, " $1 ")
      .replace(/(?<![=!<>])=(?!=)/g, " = ")
      .replace(/(?<![<])<(?!=)/g, " < ")
      .replace(/(?<![>])>(?!=)/g, " > ")
      .replace(/\s*([+\-*/%])\s*/g, " $1 ")
      // Fix unary minus after (, =, ,, return, or operators
      .replace(/([(,=<>!+\-*/%]|\bgive|\bsay)\s+-\s+(\w+|\()/g, "$1 -$2")
      // Space after control-flow keywords before '('
      .replace(/\b(when|loop|for)\s*\(/g, "$1 (")
      // Space before '{'
      .replace(/\s*\{/g, " {")
      // Clean '} else'
      .replace(/\}\s*else\b/g, "} else")
      // Clean spaces before semicolons
      .replace(/\s+;/g, ";")
      .replace(/\s{2,}/g, " ")
      .trim();

    // Restore strings/chars/comments
    s = s.replace(/__PH(\d+)__/g, (_, i) => placeholders[Number(i)]);
    return s;
  }

  function formatDukeCode(source) {
    const rawLines = source.replace(/\r\n/g, "\n").split("\n");

    // Pre-pass: attach standalone opening '{' onto previous non-empty line (K&R style)
    const mergedLines = [];
    for (const raw of rawLines) {
      const trimmed = raw.trim();
      if (
        trimmed === "{" &&
        mergedLines.length > 0 &&
        mergedLines[mergedLines.length - 1].trim() !== "" &&
        !mergedLines[mergedLines.length - 1].trim().startsWith("//") &&
        !mergedLines[mergedLines.length - 1].trim().endsWith("{")
      ) {
        mergedLines[mergedLines.length - 1] =
          mergedLines[mergedLines.length - 1].trimEnd() + " {";
      } else {
        mergedLines.push(raw);
      }
    }

    let depth = 0;
    const out = [];
    let prevBlank = false;

    for (const raw of mergedLines) {
      const trimmed = raw.trim();

      if (!trimmed) {
        if (!prevBlank && out.length > 0) {
          out.push("");
          prevBlank = true;
        }
        continue;
      }
      prevBlank = false;

      // Full-line comment: keep text intact, just indent properly
      if (trimmed.startsWith("//") || trimmed.startsWith("/*") || trimmed.startsWith("*")) {
        out.push(INDENT.repeat(depth) + trimmed);
        continue;
      }

      const formatted = formatLineCode(trimmed);

      // Count braces outside strings/chars/comments
      const stripped = formatted
        .replace(/\/\/[^\n]*/g, "")
        .replace(/\/\*[\s\S]*?\*\//g, "")
        .replace(/"(?:\\.|[^"\\])*"/g, "")
        .replace(/'(?:\\.|[^'\\])*'/g, "");

      const leadingClose = stripped.startsWith("}");
      if (leadingClose && depth > 0) {
        depth--;
      }

      out.push(INDENT.repeat(depth) + formatted);

      // Adjust depth for braces on this line
      let delta = 0;
      for (const ch of stripped) {
        if (ch === "{") delta++;
        else if (ch === "}") delta--;
      }
      // If we already decremented for the leading '}', add 1 back to delta
      depth = Math.max(0, depth + delta + (leadingClose ? 1 : 0));
    }

    // Remove trailing blank lines
    while (out.length > 0 && out[out.length - 1] === "") {
      out.pop();
    }

    return out.join("\n");
  }

  function applyFormat() {
    const formatted = formatDukeCode(codeInput.value);
    codeInput.value = formatted;
    updateEditorVisuals();
  }

  // ---------------- VS Code Editor Behavior ----------------

  function replaceRange(start, end, text, cursorStart, cursorEnd = cursorStart) {
    const val = codeInput.value;
    codeInput.value = val.slice(0, start) + text + val.slice(end);
    codeInput.selectionStart = cursorStart;
    codeInput.selectionEnd = cursorEnd;
    errorLineNumber = null;
    updateEditorVisuals();
  }

  function getLineStart(val, pos) {
    const nl = val.lastIndexOf("\n", pos - 1);
    return nl === -1 ? 0 : nl + 1;
  }

  function getLineIndent(val, pos) {
    const lineStart = getLineStart(val, pos);
    const match = val.slice(lineStart).match(/^[ \t]*/);
    return match ? match[0] : "";
  }

  codeInput.addEventListener("keydown", (e) => {
    const val = codeInput.value;
    const start = codeInput.selectionStart;
    const end = codeInput.selectionEnd;
    const hasSelection = start !== end;

    // Ctrl+Enter / Cmd+Enter -> Run
    if ((e.ctrlKey || e.metaKey) && e.key === "Enter") {
      e.preventDefault();
      runCode();
      return;
    }

    // Shift+Alt+F -> Format (VS Code shortcut)
    if (e.shiftKey && e.altKey && (e.key === "F" || e.key === "f")) {
      e.preventDefault();
      applyFormat();
      return;
    }

    // Tab / Shift+Tab
    if (e.key === "Tab") {
      e.preventDefault();
      if (e.shiftKey) {
        const lineStart = getLineStart(val, start);
        const lineSlice = val.slice(lineStart, lineStart + 4);
        let removeCount = 0;
        while (removeCount < lineSlice.length && lineSlice[removeCount] === " ") {
          removeCount++;
        }
        if (removeCount === 0 && val[lineStart] === "\t") removeCount = 1;
        if (removeCount > 0) {
          replaceRange(
            lineStart,
            lineStart + removeCount,
            "",
            Math.max(lineStart, start - removeCount),
            Math.max(lineStart, end - removeCount)
          );
        }
      } else {
        replaceRange(start, end, INDENT, start + INDENT.length);
      }
      return;
    }

    // Skip over closing delimiter if already right in front of cursor
    if (!hasSelection && CLOSERS.has(e.key) && val[start] === e.key) {
      // For quotes, only skip over if it matches next char
      if (e.key === "}" || e.key === ")" || e.key === '"' || e.key === "'") {
        e.preventDefault();
        codeInput.selectionStart = codeInput.selectionEnd = start + 1;
        return;
      }
    }

    // Auto-close pairs: {, (, ", '
    if (Object.prototype.hasOwnProperty.call(PAIRS, e.key)) {
      const closeChar = PAIRS[e.key];
      // Don't auto-close quote when directly attached to a word char
      if ((e.key === '"' || e.key === "'") && !hasSelection && /\w/.test(val[start - 1] || "")) {
        return;
      }
      e.preventDefault();
      if (hasSelection) {
        const selected = val.slice(start, end);
        replaceRange(
          start,
          end,
          e.key + selected + closeChar,
          start + 1,
          end + 1
        );
      } else {
        replaceRange(start, end, e.key + closeChar, start + 1);
      }
      return;
    }

    // Auto-dedent when typing '}' on an indented blank line
    if (!hasSelection && e.key === "}") {
      const lineStart = getLineStart(val, start);
      const beforeCursor = val.slice(lineStart, start);
      if (/^[ ]{4,}$/.test(beforeCursor)) {
        e.preventDefault();
        replaceRange(start - 4, start, "}", start - 3);
        return;
      }
    }

    // Pair Backspace: delete both characters when cursor is inside empty pair
    if (!hasSelection && e.key === "Backspace" && start > 0) {
      const prev = val[start - 1];
      const next = val[start];
      if (PAIRS[prev] && PAIRS[prev] === next) {
        e.preventDefault();
        replaceRange(start - 1, start + 1, "", start - 1);
        return;
      }
    }

    // Smart Enter: expand `{|}` and preserve/increase indentation
    if (e.key === "Enter") {
      e.preventDefault();
      const baseIndent = getLineIndent(val, start);
      const prevNonSpace = val.slice(0, start).trimEnd().slice(-1);
      const nextChar = val[end];

      if (prevNonSpace === "{" && nextChar === "}") {
        const inner = "\n" + baseIndent + INDENT;
        const closing = "\n" + baseIndent;
        replaceRange(start, end, inner + closing, start + inner.length);
      } else if (prevNonSpace === "{") {
        const insert = "\n" + baseIndent + INDENT;
        replaceRange(start, end, insert, start + insert.length);
      } else {
        const insert = "\n" + baseIndent;
        replaceRange(start, end, insert, start + insert.length);
      }
      return;
    }
  });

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
    const frag = document.createDocumentFragment();
    for (const item of snap.consoleOutput) {
      const div = document.createElement("div");
      div.className = `out-line${item.kind === "input" ? " is-input" : ""}`;
      div.textContent = item.kind === "input" ? `> ${item.text}` : item.text;
      frag.appendChild(div);
    }
    if (snap.outputTruncatedCount > 0) {
      const note = document.createElement("div");
      note.className = "out-line is-note";
      note.textContent = `... (${snap.outputTruncatedCount.toLocaleString()} additional output lines omitted)`;
      frag.appendChild(note);
    }
    outputBody.appendChild(frag);
    outputBody.scrollTop = outputBody.scrollHeight;
  }

  function appendError(msg) {
    const div = document.createElement("div");
    div.className = "out-line is-error";
    div.textContent = msg;
    outputBody.appendChild(div);
    outputBody.scrollTop = outputBody.scrollHeight;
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

  // ---------------- Run, Stop & Ask Input ----------------

  function setRunningUI(running) {
    isRunning = running;
    runBtn.textContent = running ? "Stop" : "Run";
    runBtn.classList.toggle("btn-danger", running);
    runBtn.classList.toggle("btn-primary", !running);
    runBtn.title = running ? "Stop running program" : "Run code (Ctrl+Enter)";
  }

  function cancelScheduledRun() {
    if (runFrameId !== null) {
      cancelAnimationFrame(runFrameId);
      runFrameId = null;
    }
  }

  function stopExecution(reason = "Stopped by user") {
    cancelScheduledRun();
    hideAskPrompt();
    if (vm) {
      const snap = vm.stop();
      renderOutput(snap);
      if (lastCompiled) renderPipeline(lastCompiled, snap);
      appendError(reason);
      setStatus(`Stopped (${snap.stepsExecuted.toLocaleString()} VM steps)`, "err");
    }
    setRunningUI(false);
  }

  function showAskPrompt(info) {
    askPromptLabel.textContent = `ask ${info.varName} (${info.varType}):`;
    askPromptField.value = "";
    askPromptForm.classList.remove("hidden");
    askPromptField.focus();
  }

  function hideAskPrompt() {
    askPromptForm.classList.add("hidden");
  }

  function pumpExecution() {
    if (!vm) {
      setRunningUI(false);
      return;
    }

    try {
      const snap = vm.runChunk(2500);
      const elapsed = performance.now() - runStartTime;

      if (snap.status === "WAITING_INPUT") {
        cancelScheduledRun();
        setRunningUI(false);
        renderOutput(snap);
        if (lastCompiled) renderPipeline(lastCompiled, snap);
        setStatus(`Waiting for input (${snap.waitingForInput.varName})`, "wait");
        showAskPrompt(snap.waitingForInput);
        return;
      }

      if (snap.status === "HALTED") {
        cancelScheduledRun();
        setRunningUI(false);
        renderOutput(snap);
        if (lastCompiled) renderPipeline(lastCompiled, snap);
        setStatus(`Done in ${elapsed.toFixed(1)}ms (${snap.stepsExecuted.toLocaleString()} VM steps)`, "ok");
        return;
      }

      if (elapsed >= MAX_RUN_MS) {
        stopExecution(`Execution timed out after ${(MAX_RUN_MS / 1000).toFixed(1)}s (possible infinite loop).`);
        return;
      }

      // Still running: stream output live and schedule next non-blocking chunk
      renderOutput(snap);
      setStatus(`Running... (${snap.stepsExecuted.toLocaleString()} steps)`, "wait");
      runFrameId = requestAnimationFrame(pumpExecution);
    } catch (err) {
      cancelScheduledRun();
      setRunningUI(false);
      if (vm) {
        const snap = vm.getSnapshot();
        if (snap.consoleOutput.length > 0) {
          renderOutput(snap);
        }
        if (lastCompiled) renderPipeline(lastCompiled, snap);
      }
      const isInf = /infinite loop|stack overflow/i.test(err.message || "");
      setStatus(isInf ? "Stopped (Infinite Loop)" : "Runtime Error", "err");
      appendError(err.message || String(err));
    }
  }

  function runCode() {
    if (isRunning) {
      stopExecution("Execution stopped by user.");
      return;
    }

    cancelScheduledRun();
    hideAskPrompt();
    errorLineNumber = null;
    updateEditorVisuals();
    outputBody.innerHTML = "";

    runStartTime = performance.now();
    try {
      const lexer = new DukeLang.Lexer(codeInput.value);
      const parser = new DukeLang.Parser(lexer);
      lastCompiled = parser.parseProgram();

      if (lastCompiled.lexErrors && lastCompiled.lexErrors.length > 0) {
        const firstErr = lastCompiled.lexErrors[0];
        errorLineNumber = firstErr.line;
        updateEditorVisuals();
        setStatus("Lexer Error", "err");
        for (const le of lastCompiled.lexErrors) {
          appendError(`Lexer error (line ${le.line}): ${le.message}`);
        }
        return;
      }

      vm = new DukeLang.VirtualMachine(lastCompiled.symbolTable, lastCompiled.tac);
      vm.resetExecution([]);
      setRunningUI(true);
      pumpExecution();
    } catch (err) {
      setRunningUI(false);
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
    runStartTime = performance.now();
    setRunningUI(true);
    pumpExecution();
  });

  function clearOutput() {
    if (isRunning) {
      cancelScheduledRun();
      if (vm) vm.stop();
      setRunningUI(false);
    }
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
  runBtn.addEventListener("click", runCode);
  formatBtn.addEventListener("click", applyFormat);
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
