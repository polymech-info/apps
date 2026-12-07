import { spawnSync } from "node:child_process";
import { existsSync } from "node:fs";

const name = process.platform === "win32" ? "voice-recorder.exe" : "voice-recorder";
const candidates = [`build/${name}`, `build/Release/${name}`, `build/Debug/${name}`];
const exe = candidates.find((path) => existsSync(path));
if (!exe) {
    console.error("voice-recorder is not built");
    process.exit(1);
}
const child = spawnSync(exe, { stdio: "inherit" });
process.exit(child.status ?? 1);
