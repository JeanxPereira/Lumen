// The test addon on a free port, and a program run against it: node Run.mjs <folder with the clips> <program> [arguments]
import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { start } from './Server.mjs';

const [folder, program, ...rest] = process.argv.slice(2);
const { port, securePort } = await start(0, folder);
const preferences = mkdtempSync(join(tmpdir(), 'lumen-photon-'));   // never the person's own
const child = spawn(program, rest, { stdio: 'inherit', env: { ...process.env, GLASSIER_PREFERENCES: preferences, TEST_ADDON: `http://127.0.0.1:${port}`, TEST_CLIPS: folder, TEST_ADDON_SECURE: `https://127.0.0.1:${securePort}` } });
child.on('error', (error) => { console.error(error.message); process.exit(1); });
child.on('exit', (code) => { rmSync(preferences, { recursive: true, force: true }); process.exit(code ?? 1); });
