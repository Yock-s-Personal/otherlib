// tokenizes lines of a file with a grammar and VS Code's own tokenizer, and prints each word's innermost scope
//   node tokens.js <folder that holds vscode-textmate and vscode-oniguruma> <grammar> <its scope name> <lines>
const fs = require('fs');
const [base, grammarPath, scopeName, linesPath] = process.argv.slice(2);
const tm = require(base + '/vscode-textmate/release/main.js');
const onig = require(base + '/vscode-oniguruma/release/main.js');
const wasm = fs.readFileSync(base + '/vscode-oniguruma/release/onig.wasm').buffer;
const lines = fs.readFileSync(linesPath, 'utf8').split(/\r?\n/);
(async () => {
  await onig.loadWASM(wasm);
  const registry = new tm.Registry({
    onigLib: Promise.resolve({ createOnigScanner: (p) => new onig.OnigScanner(p), createOnigString: (s) => new onig.OnigString(s) }),
    loadGrammar: async () => tm.parseRawGrammar(fs.readFileSync(grammarPath, 'utf8'), grammarPath),
  });
  const grammar = await registry.loadGrammar(scopeName);
  let stack = tm.INITIAL;
  for (const line of lines) {
    const r = grammar.tokenizeLine(line, stack);
    stack = r.ruleStack;
    if (!line.trim()) { continue; }
    console.log('> ' + line);
    for (const t of r.tokens) {
      const text = line.substring(t.startIndex, t.endIndex);
      if (!text.trim()) { continue; }
      console.log('    ' + JSON.stringify(text).padEnd(22) + t.scopes[t.scopes.length - 1]);
    }
  }
})();
