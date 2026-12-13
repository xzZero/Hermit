"use strict";
// 0.3.2: the setup wizard's "Install Xcode for iOS development". Off by default; on, Install waits
// for a .xip that hermitd's check accepts; after setup starts, the choice goes to hermitd, which
// installs Xcode once macOS is set up. Usage: node setup_xcode_test.js <src/wsm-manager/setup.js>
const { load, settle, reply, check, done } = require("./fake_dom");
const file = process.argv[2];

const unhandled = [];
process.on("unhandledRejection", (e) => unhandled.push(String(e && e.stack || e)));

const GOOD = "H:\\WSMac-share\\Xcode_26.6_Universal.xip", NEW = "H:\\WSMac-share\\Xcode_27.2.xip";
const CHECKS = {
  [GOOD]: { ok: true, version: "26.6", need_bytes: 37e9, free_bytes: 500e9 },
  [NEW]: { ok: false, error: "Xcode 27.2 runs only on Apple silicon Macs, and macOS in Hermit runs on an Intel processor. Choose Xcode 26 or earlier." },
};

async function wizard({ free = 500e9, xcodeInstall = () => reply({ ok: true, pending: true }) } = {}) {
  const posts = [];
  let picked = GOOD;
  const fetch = async (url, init = {}) => {
    const path = url.replace(/^https?:\/\/[^/]+/, "");
    const body = init.body ? JSON.parse(init.body) : null;
    if (init.method === "POST") posts.push({ path, body });
    if (path === "/api/setup/progress") return reply({ state: "idle" });
    if (path === "/api/setup/plan") return reply({ free_bytes: free, disk_needed_bytes: 40e9 });
    if (path === "/api/dialog/pick-xcode") return reply({ ok: true, job: 11 }, 202);
    if (path === "/api/jobs?id=11") return reply({ id: 11, state: "done", result: picked ? { ok: true, path: picked } : { ok: false, cancelled: true } });
    if (path === "/api/xcode/check") return reply(CHECKS[body.path]);
    if (path === "/api/xcode/install") return xcodeInstall(body);
    if (path === "/api/setup/begin") return reply({ ok: true });
    return reply({});
  };
  const w = load(file, { fetch, expose: ["S", "go"], before: (doc) => {
    for (const s of ["welcome", "runtime", "review", "install"]) { const li = doc.createElement("li"); li.dataset.step = s; doc.getElementById("steps").appendChild(li); }
  } });
  await settle();
  await w.exposed.go("review"); await settle();
  const pane = w.document.getElementById("pane");
  const el = (id) => w.document.getElementById(id);
  const install = () => pane.querySelectorAll("button").find((b) => b.textContent === "Install");
  const toggle = async (on) => { el("xcode-on").checked = on; el("xcode-on").onchange(); await settle(); };
  const pick = async (path) => { picked = path; await el("xcode-pick").onclick(); await settle(); };
  return { ...w, pane, el, install, toggle, pick, posts };
}

(async () => {
  {   // xcode_is_off_by_default_and_setup_does_not_ask_for_it
    const w = await wizard();
    check(w.el("xcode-on").checked === false && w.el("xcode-pick").hidden === true, "Xcode option off by default, no file button");
    check(!w.install().disabled, "Install is enabled without Xcode");
    await w.install().click(); await settle();
    check(w.exposed.S.step === "install", "setup starts");
    check(!w.posts.some((p) => p.path.startsWith("/api/xcode/")), "no Xcode request when the option is off");
  }
  {   // xcode_on_needs_an_accepted_xip
    const w = await wizard();
    await w.toggle(true);
    check(w.el("xcode-pick").hidden === false, "Choose Xcode .xip… shown when the option is on");
    check(w.install().disabled, "Install waits for an Xcode .xip");
    await w.pick(NEW);
    check(w.el("xcode-info").textContent.includes("only on Apple silicon"), "Xcode 27 refused with hermitd's reason: " + w.el("xcode-info").textContent);
    check(w.el("xcode-info").className === "err", "the refusal is shown as an error");
    check(w.install().disabled, "Install stays disabled after a refused .xip");
    await w.pick(null);   // the picker was closed: nothing changes
    check(w.install().disabled && w.exposed.S.xcode === null, "a closed picker keeps Install disabled");
    await w.pick(GOOD);
    check(w.el("xcode-info").textContent.includes("Xcode 26.6") && w.el("xcode-info").textContent.includes("37 GB"),
          "the accepted Xcode, its version and space: " + w.el("xcode-info").textContent);
    check(!w.install().disabled, "Install is enabled with an accepted .xip");
    await w.install().click(); await settle();
    const begin = w.posts.findIndex((p) => p.path === "/api/setup/begin"), xc = w.posts.findIndex((p) => p.path === "/api/xcode/install");
    check(begin >= 0 && xc > begin, "the Xcode choice goes to hermitd after setup started");
    check(xc >= 0 && w.posts[xc].body.path === GOOD, "hermitd gets the chosen .xip");
    check(w.exposed.S.step === "install", "setup goes on to its progress");
    await w.toggle(false);   // (not reachable in the UI any more; S stays consistent)
  }
  {   // xcode_space_counts_toward_setup
    const w = await wizard({ free: 60e9 });
    check(!w.install().disabled, "60 GB is enough for macOS alone");
    await w.toggle(true); await w.pick(GOOD);
    check(w.install().disabled, "macOS (40 GB) and Xcode (37 GB) do not fit in 60 GB");
    check(w.pane.querySelectorAll(".err").some((e) => e.textContent.includes("with Xcode")), "the space error names Xcode");
    await w.toggle(false);
    check(!w.install().disabled, "turning Xcode off again allows setup");
  }
  {   // xcode_refused_after_begin_does_not_stop_setup
    const w = await wizard({ xcodeInstall: () => reply({ ok: false, error: "Hermit's drive is full." }, 400) });
    await w.toggle(true); await w.pick(GOOD);
    await w.install().click(); await settle();
    check(w.exposed.S.step === "install", "setup goes on");
    check(w.pane.querySelectorAll(".warn").some((e) => e.textContent.startsWith("Hermit's drive is full.") && e.textContent.includes("Settings > Developer")),
          "the Xcode refusal is shown on the progress page");
  }
  check(unhandled.length === 0, "no unhandled rejection: " + unhandled.join("|"));
  done("setup_xcode_test");
})().catch((e) => { console.error("setup_xcode_test: " + (e && e.stack || e)); process.exit(1); });
