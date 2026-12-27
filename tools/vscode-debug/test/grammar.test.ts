import assert from "node:assert/strict";
import * as fs from "node:fs";
import * as path from "node:path";
import { describe, it } from "node:test";

interface Rule {
  match?: string;
  begin?: string;
  end?: string;
  name?: string;
  captures?: Record<string, { name: string }>;
  patterns?: Rule[] | { include: string }[];
  include?: string;
}

const root = path.resolve(__dirname, "../..");
const grammar = JSON.parse(
  fs.readFileSync(path.join(root, "syntaxes/bbcbasic.tmLanguage.json"), "utf8"),
);

/**
 * A small TextMate matcher: at each position the earliest match among the
 * rules in scope wins and begin/end rules nest. Enough to check the scopes
 * the grammar gives, without a full TextMate engine. Lines are independent
 * except that an open begin/end rule carries over to the next line.
 */
function tokenise(text: string): [string, string][] {
  const out: [string, string][] = [];
  const flatten = (rules: Rule[]): Rule[] =>
    rules.flatMap((r) =>
      r.include
        ? flatten([grammar.repository[r.include.slice(1)]])
        : r.patterns && !r.match && !r.begin
          ? flatten(r.patterns as Rule[])
          : [r],
    );
  const find = (re: RegExp, line: string, from: number): RegExpExecArray | null => {
    const g = new RegExp(re.source, "g");
    g.lastIndex = from;
    return g.exec(line);
  };
  /** Open rules, innermost last. */
  const stack: Rule[] = [];
  for (const line of text.split("\n")) {
    let pos = 0;
    while (pos < line.length) {
      const scope = stack.length ? stack[stack.length - 1] : undefined;
      const rules = flatten(scope ? (scope.patterns as Rule[]) : grammar.patterns);
      let best: { m: RegExpExecArray; rule?: Rule } | undefined;
      if (scope) {
        const m = find(new RegExp(scope.end!), line, pos);
        if (m) {
          best = { m };
        }
      }
      for (const rule of rules) {
        const m = find(new RegExp(rule.match ?? rule.begin!), line, pos);
        if (m && m[0].length > 0 && (!best || m.index < best.m.index)) {
          best = { m, rule };
        }
      }
      if (!best) {
        break;
      }
      const { m, rule } = best;
      pos = m.index + m[0].length;
      if (!rule) {
        out.push([m[0], "end"]);
        stack.pop();
      } else if (rule.match) {
        if (rule.captures) {
          for (const [i, cap] of Object.entries(rule.captures)) {
            out.push([m[Number(i)], cap.name]);
          }
        } else {
          out.push([m[0], rule.name!]);
        }
      } else {
        out.push([m[0], "begin"]);
        stack.push(rule);
      }
    }
  }
  return out;
}

const scopeOf = (tokens: [string, string][], text: string): string | undefined =>
  tokens.find(([t]) => t === text)?.[1];

describe("BBC BASIC grammar", () => {
  it("is valid JSON naming its scope", () => {
    assert.equal(grammar.scopeName, "source.bbcbasic");
    for (const name of ["line-number", "rem", "string", "assembler", "keyword"]) {
      assert.ok(grammar.repository[name], name);
    }
  });

  it("scopes line numbers, keywords, strings and numbers", () => {
    const t = tokenise('10 PRINT "HI ""THERE""" : A%=&FF+1.5E3');
    assert.equal(scopeOf(t, "10"), "constant.numeric.line-number.bbcbasic");
    assert.equal(scopeOf(t, "PRINT"), "keyword.control.bbcbasic");
    assert.equal(scopeOf(t, "&FF"), "constant.numeric.hex.bbcbasic");
    assert.equal(scopeOf(t, "1.5E3"), "constant.numeric.decimal.bbcbasic");
    assert.equal(scopeOf(t, "A%"), "variable.other.bbcbasic");
    assert.ok(t.some(([text, s]) => s === "constant.character.escape.bbcbasic" && text === '""'));
  });

  it("takes REM to the end of the line, even over keywords", () => {
    const t = tokenise("20 REM PRINT this: GOTO 10");
    assert.equal(scopeOf(t, "REM PRINT this: GOTO 10"), "comment.line.rem.bbcbasic");
  });

  it("scopes star commands, DATA and procedure names", () => {
    assert.equal(scopeOf(tokenise("30 *FX 15,0"), "*FX 15,0"), "meta.star-command.bbcbasic string.unquoted.bbcbasic");
    assert.equal(scopeOf(tokenise("40 X=1:*SPOOL"), "*SPOOL"), "meta.star-command.bbcbasic string.unquoted.bbcbasic");
    assert.equal(scopeOf(tokenise("50 DATA 1,2,HELLO"), " 1,2,HELLO"), "string.unquoted.data.bbcbasic");
    assert.equal(scopeOf(tokenise("60 PROCdraw(1)"), "draw"), "entity.name.function.bbcbasic");
  });

  it("scopes assembler blocks: labels, mnemonics, OPT and comments", () => {
    const t = tokenise("100 [OPT pass% : .loop LDA #0 : JSR &FFEE\n110 \\ clear\n120 BNE loop ]");
    assert.equal(scopeOf(t, "OPT"), "keyword.other.opt.bbcbasic");
    assert.equal(scopeOf(t, ".loop"), "entity.name.label.bbcbasic");
    assert.equal(scopeOf(t, "LDA"), "keyword.other.mnemonic.bbcbasic");
    assert.equal(scopeOf(t, "JSR"), "keyword.other.mnemonic.bbcbasic");
    assert.equal(scopeOf(t, "\\ clear"), "comment.line.assembler.bbcbasic");
    assert.equal(scopeOf(t, "BNE"), "keyword.other.mnemonic.bbcbasic");
    assert.equal(t[t.length - 1][1], "end");
  });

  it("is registered by the package", () => {
    const pkg = JSON.parse(fs.readFileSync(path.join(root, "package.json"), "utf8"));
    assert.equal(pkg.contributes.grammars[0].path, "./syntaxes/bbcbasic.tmLanguage.json");
    assert.ok(fs.existsSync(path.join(root, pkg.contributes.languages[0].configuration)));
    assert.ok(fs.existsSync(path.join(root, pkg.contributes.snippets[0].path)));
  });
});
