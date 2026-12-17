import assert from "node:assert/strict";
import { it } from "node:test";

import { compareVersions, parseVersion } from "../src/version.ts";

it("parses a.b.c.d and nothing else", () => {
  assert.deepEqual(parseVersion("0.23.3.1"), [0, 23, 3, 1]);
  for (const tag of ["v0.23.3.1", "0.23.3", "0.23.3.1.1", "0.23.3.1-rc1", "", "0.23.x.1"]) {
    assert.equal(parseVersion(tag), null, tag);
  }
});

it("compares numerically", () => {
  const cmp = (a: string, b: string) =>
    Math.sign(compareVersions(parseVersion(a)!, parseVersion(b)!));
  assert.equal(cmp("0.23.3.1", "0.23.0.1"), 1);
  assert.equal(cmp("0.23.0.1", "0.23.3.1"), -1);
  assert.equal(cmp("0.23.3.1", "0.23.3.1"), 0);
  assert.equal(cmp("0.10.0.1", "0.9.9.9"), 1);
  assert.equal(cmp("1.0.0.0", "0.99.99.99"), 1);
  assert.equal(cmp("0.23.3.2", "0.23.3.10"), -1);
});
