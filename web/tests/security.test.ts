import { describe, expect, it } from "vitest";

import { toCsv } from "../lib/reports";
import { safeNext } from "../lib/safe-next";

describe("safeNext (post-login redirect)", () => {
  it("keeps same-site paths", () => {
    expect(safeNext("/admin")).toBe("/admin");
    expect(safeNext("/admin/students/abc?x=1#top")).toBe("/admin/students/abc?x=1#top");
    expect(safeNext("/me/history")).toBe("/me/history");
  });

  it("sends everything else to /", () => {
    for (const bad of [
      "",
      "admin",
      "//evil.example",
      "/\\evil.example",
      "\\\\evil.example",
      "/\t/evil.example",
      "https://evil.example/admin",
      "javascript:alert(1)",
      "/%5C%5Cevil.example".replace(/%5C/g, "\\"),
    ]) {
      expect(safeNext(bad), JSON.stringify(bad)).toBe("/");
    }
  });
});

describe("toCsv (spreadsheet formula injection)", () => {
  it("neutralises text that a spreadsheet would run as a formula", () => {
    expect(toCsv([{ fw: "=HYPERLINK(\"http://x\")" }])).toBe('fw\n"\'=HYPERLINK(""http://x"")"\n');
    expect(toCsv([{ a: "+1+1", b: "@SUM(A1)", c: "-2+3" }])).toBe("a,b,c\n'+1+1,'@SUM(A1),'-2+3\n");
  });

  it("leaves numbers, negative numbers and the anonymous card mark alone", () => {
    expect(toCsv([{ rssi: -70, s: "-70", f: "-1.5", uid: "-", t: "plastic" }])).toBe("rssi,s,f,uid,t\n-70,-70,-1.5,-,plastic\n");
  });

  it("quotes carriage returns too", () => {
    expect(toCsv([{ a: "x\ry" }])).toBe('a\n"x\ry"\n');
  });
});
