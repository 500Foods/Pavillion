/**
 * @vitest-environment jsdom
 */
import { expect, test } from "vitest";
import { accountDocument, accountFromText } from "./account-transfer.js";

const row = {
  id: "local",
  number: "001",
  name: "Work",
  username: "andrew@example.test",
  kind: "jmap",
  sessionUrl: "https://example.test/.well-known/jmap",
  caFile: "/etc/pavillion/ca.pem",
  color: "#2a7",
  icon: "",
  secret: "nope",
  capabilities: ["mail"],
};

test("account JSON keeps portable settings and drops local identity and secrets", async () => {
  const text = await accountDocument({}, row);
  const pack = JSON.parse(text);
  expect(pack.kind).toBe("pavillion.account");
  expect(pack.account.username).toBe("andrew@example.test");
  expect(pack.account.caFile).toBe("/etc/pavillion/ca.pem");
  expect(pack.account.id).toBeUndefined();
  expect(pack.account.number).toBeUndefined();
  expect(text).not.toContain("nope");
  expect(text).not.toContain("capabilities");
});

test("import rejects a secret-bearing or incomplete file", async () => {
  await expect(accountFromText({}, "{")).rejects.toThrow(/valid Pavillion account/);
  await expect(accountFromText({}, JSON.stringify({ kind: "pavillion.account", version: 1, account: { name: "X" } }))).rejects.toThrow(/valid Pavillion account/);
  const account = await accountFromText({}, await accountDocument({}, row));
  expect(account.username).toBe("andrew@example.test");
  expect(account.id).toBeUndefined();
});
