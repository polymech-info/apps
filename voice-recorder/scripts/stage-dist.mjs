import { copyFileSync, existsSync, mkdirSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const root = join(dirname(fileURLToPath(import.meta.url)), "..");
const pkg = JSON.parse(readFileSync(join(root, "package.json"), "utf8"));
const version = pkg.version ?? "0.0.0";
const arch = process.arch === "x64" || process.arch === "arm64" ? process.arch : "x64";
const builtName = process.platform === "win32" ? "voice-recorder.exe" : "voice-recorder";
const candidates = [
    join(root, "build", builtName),
    join(root, "build", "Release", builtName),
    join(root, "build", "Debug", builtName),
];
const src = candidates.find((path) => existsSync(path));
if (!src) {
    console.error("voice-recorder is not built (expected under build/)");
    process.exit(1);
}

const distDir = join(root, "dist");
mkdirSync(distDir, { recursive: true });
const ext = process.platform === "win32" ? ".exe" : "";
const dest = join(distDir, `voice-recorder-${version}-${arch}${ext}`);
copyFileSync(src, dest);
console.log(`staged ${dest}`);