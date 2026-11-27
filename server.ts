import express from 'express';
import { execFile } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { promisify } from 'node:util';
import { createServer as createViteServer } from 'vite';

const execFileAsync = promisify(execFile);
const ROOT_DIR = process.cwd();
const CLI_BIN = path.join(ROOT_DIR, 'cpp', 'build', 'processweaver_cli');
const TEST_BIN = path.join(ROOT_DIR, 'cpp', 'build', 'processweaver_tests');
const REPORTS_DIR = path.join(ROOT_DIR, 'reports');

fs.mkdirSync(REPORTS_DIR, { recursive: true });

function sanitizeProject(id: unknown): 'stable_core' | 'rapid_edge' {
  return id === 'rapid_edge' ? 'rapid_edge' : 'stable_core';
}

async function runCli(args: string[]): Promise<{ stdout: string; stderr: string; exitCode: number }> {
  try {
    const { stdout, stderr } = await execFileAsync(CLI_BIN, args, {
      cwd: ROOT_DIR,
      maxBuffer: 16 * 1024 * 1024,
    });
    return { stdout, stderr, exitCode: 0 };
  } catch (err: unknown) {
    const e = err as { stdout?: string; stderr?: string; code?: number; message?: string };
    return {
      stdout: e.stdout ?? '',
      stderr: e.stderr ?? e.message ?? 'CLI execution failed',
      exitCode: typeof e.code === 'number' ? e.code : 1,
    };
  }
}

async function startServer() {
  const app = express();
  app.use(express.json({ limit: '2mb' }));

  app.get('/api/health', (_req, res) => {
    res.json({ ok: true, cliExists: fs.existsSync(CLI_BIN), testsExist: fs.existsSync(TEST_BIN) });
  });

  app.get('/api/analyze', async (req, res) => {
    const project = sanitizeProject(req.query.project);
    const dslPath = path.join(ROOT_DIR, 'data', 'configs', 'process_tobe.pw');
    const htmlOut = path.join(REPORTS_DIR, `${project}.html`);
    const manifestOut = path.join(REPORTS_DIR, `${project}_manifest.json`);

    const result = await runCli([
      '--analyze',
      '--project',
      project,
      '--dsl',
      dslPath,
      '--export-html',
      htmlOut,
      '--manifest-out',
      manifestOut,
    ]);

    if (result.exitCode !== 0) {
      res.status(500).json({ error: result.stderr || result.stdout });
      return;
    }
    try {
      res.json(JSON.parse(result.stdout));
    } catch {
      res.status(500).json({ error: 'Invalid JSON returned from C++ core' });
    }
  });

  app.post('/api/analyze/custom', async (req, res) => {
    const project = sanitizeProject(req.body?.project);
    const dslSource = typeof req.body?.dsl === 'string' ? req.body.dsl : '';
    if (!dslSource.trim()) {
      res.status(400).json({ error: 'Пустой текст модели To-Be DSL' });
      return;
    }
    const customDslPath = path.join('/tmp', `pw_custom_${Date.now()}.pw`);
    fs.writeFileSync(customDslPath, dslSource, 'utf-8');

    const parseRes = await runCli(['--parse-dsl', '--dsl', customDslPath]);
    if (parseRes.exitCode !== 0) {
      fs.unlinkSync(customDslPath);
      try {
        res.status(400).json(JSON.parse(parseRes.stdout));
      } catch {
        res.status(400).json({ ok: false, error: parseRes.stderr || parseRes.stdout });
      }
      return;
    }

    const htmlOut = path.join(REPORTS_DIR, `${project}.html`);
    const manifestOut = path.join(REPORTS_DIR, `${project}_manifest.json`);
    const runRes = await runCli([
      '--analyze',
      '--project',
      project,
      '--dsl',
      customDslPath,
      '--export-html',
      htmlOut,
      '--manifest-out',
      manifestOut,
    ]);
    fs.unlinkSync(customDslPath);

    if (runRes.exitCode !== 0) {
      res.status(500).json({ error: runRes.stderr || runRes.stdout });
      return;
    }
    res.json(JSON.parse(runRes.stdout));
  });

  app.post('/api/dsl/validate', async (req, res) => {
    const dslSource = typeof req.body?.dsl === 'string' ? req.body.dsl : '';
    const tmpPath = path.join('/tmp', `pw_validate_${Date.now()}.pw`);
    fs.writeFileSync(tmpPath, dslSource, 'utf-8');
    const result = await runCli(['--parse-dsl', '--dsl', tmpPath]);
    fs.unlinkSync(tmpPath);

    try {
      const parsed = JSON.parse(result.stdout);
      res.status(result.exitCode === 0 ? 200 : 400).json(parsed);
    } catch {
      res.status(500).json({ ok: false, error: result.stderr || result.stdout });
    }
  });

  app.get('/api/compare', async (_req, res) => {
    const [r1, r2] = await Promise.all([
      runCli(['--analyze', '--project', 'stable_core']),
      runCli(['--analyze', '--project', 'rapid_edge']),
    ]);
    if (r1.exitCode !== 0 || r2.exitCode !== 0) {
      res.status(500).json({ error: r1.stderr || r2.stderr });
      return;
    }
    res.json({
      stable_core: JSON.parse(r1.stdout),
      rapid_edge: JSON.parse(r2.stdout),
    });
  });

  app.get('/api/runs', async (req, res) => {
    const project = typeof req.query.project === 'string' ? req.query.project : '';
    const args = ['--list-runs'];
    if (project) args.push('--project', sanitizeProject(project));
    const result = await runCli(args);
    if (result.exitCode !== 0) {
      res.status(500).json({ error: result.stderr });
      return;
    }
    res.json(JSON.parse(result.stdout));
  });

  app.get('/api/benchmark', async (req, res) => {
    const project = sanitizeProject(req.query.project);
    const result = await runCli(['--benchmark', '--project', project]);
    if (result.exitCode !== 0) {
      res.status(500).json({ error: result.stderr });
      return;
    }
    res.json(JSON.parse(result.stdout));
  });

  app.get('/api/tests', async (_req, res) => {
    try {
      const { stdout } = await execFileAsync(TEST_BIN, [], { cwd: ROOT_DIR });
      const lines = stdout.split('\n').filter(Boolean);
      const tests = lines
        .filter((l) => l.startsWith('[PASS]') || l.startsWith('[FAIL]'))
        .map((l) => ({
          status: l.startsWith('[PASS]') ? 'PASS' : 'FAIL',
          name: l.slice(7).trim(),
        }));
      res.json({ ok: true, count: tests.length, tests, raw: stdout });
    } catch (err: unknown) {
      const e = err as { stdout?: string; stderr?: string };
      res.status(500).json({ ok: false, raw: e.stdout ?? e.stderr ?? 'Test execution error' });
    }
  });

  app.get('/api/report/:project', (req, res) => {
    const project = sanitizeProject(req.params.project);
    const htmlPath = path.join(REPORTS_DIR, `${project}.html`);
    if (!fs.existsSync(htmlPath)) {
      res.status(404).send('Report not generated yet. Run analysis first.');
      return;
    }
    res.setHeader('Content-Type', 'text/html; charset=utf-8');
    res.send(fs.readFileSync(htmlPath, 'utf-8'));
  });

  app.get('/api/manifest/:project', (req, res) => {
    const project = sanitizeProject(req.params.project);
    const mPath = path.join(REPORTS_DIR, `${project}_manifest.json`);
    if (!fs.existsSync(mPath)) {
      res.status(404).json({ error: 'Manifest not generated yet' });
      return;
    }
    res.setHeader('Content-Type', 'application/json; charset=utf-8');
    res.send(fs.readFileSync(mPath, 'utf-8'));
  });

  app.get('/api/configs', (_req, res) => {
    const dsl = fs.readFileSync(path.join(ROOT_DIR, 'data', 'configs', 'process_tobe.pw'), 'utf-8');
    const roles = fs.readFileSync(path.join(ROOT_DIR, 'data', 'configs', 'roles.json'), 'utf-8');
    const modules = fs.readFileSync(path.join(ROOT_DIR, 'data', 'configs', 'modules.json'), 'utf-8');
    res.json({ dsl, roles, modules });
  });

  app.get('/api/download-archive', async (req, res) => {
    const isTar = req.query.format === 'tar.gz';
    const ext = isTar ? 'tar.gz' : 'zip';
    const outPath = path.join('/tmp', `ProcessWeaver_TRPO_122ISP_${Date.now()}.${ext}`);

    try {
      if (isTar) {
        await execFileAsync(
          'tar',
          [
            '--exclude=node_modules',
            '--exclude=dist',
            '--exclude=cpp/build',
            '--exclude=*.zip',
            '--exclude=public/assets/aistudio',
            '-czf',
            outPath,
            '.',
          ],
          { cwd: ROOT_DIR },
        );
      } else {
        const pyScript = `
import os, zipfile
root = ${JSON.stringify(ROOT_DIR)}
out_zip = ${JSON.stringify(outPath)}
exclude_dirs = {'node_modules', 'dist', '.next'}
with zipfile.ZipFile(out_zip, 'w', zipfile.ZIP_DEFLATED) as zf:
    for dirpath, dirnames, filenames in os.walk(root):
        rel_dir = os.path.relpath(dirpath, root)
        if rel_dir == '.':
            rel_dir = ''
        dirnames[:] = [
            d for d in dirnames
            if d not in exclude_dirs
            and not (rel_dir == 'cpp' and d == 'build')
            and not (rel_dir == 'public/assets' and d == 'aistudio')
        ]
        for fn in filenames:
            if fn.endswith('.zip') or fn.endswith('.tar.gz'):
                continue
            full_path = os.path.join(dirpath, fn)
            arc_name = os.path.join('ProcessWeaver', rel_dir, fn) if rel_dir else os.path.join('ProcessWeaver', fn)
            zf.write(full_path, arc_name)
`;
        await execFileAsync('python3', ['-c', pyScript], { cwd: ROOT_DIR });
      }

      const buf = fs.readFileSync(outPath);
      fs.unlink(outPath, () => {});
      res.setHeader('Content-Type', isTar ? 'application/gzip' : 'application/zip');
      res.setHeader('Content-Disposition', `attachment; filename="ProcessWeaver_TRPO_122ISP.${ext}"`);
      res.setHeader('Cache-Control', 'no-store');
      res.setHeader('Content-Length', String(buf.length));
      res.status(200).send(buf);
    } catch (err: unknown) {
      if (fs.existsSync(outPath)) fs.unlink(outPath, () => {});
      res.status(500).json({ error: err instanceof Error ? err.message : 'Archive creation failed' });
    }
  });

  app.get('/api/docs/:name', (req, res) => {
    const allowed = new Set([
      'SRS.md',
      'ARCHITECTURE_UML.md',
      'DATABASE_ER.md',
      'ALGORITHMS.md',
      'BUILD_AND_RUN.md',
      'TEST_AND_BENCHMARK_REPORT.md',
    ]);
    const name = req.params.name;
    if (!allowed.has(name)) {
      res.status(404).json({ error: 'Document not found' });
      return;
    }
    const p = path.join(ROOT_DIR, 'docs', name);
    if (!fs.existsSync(p)) {
      res.status(404).json({ error: 'Document file missing' });
      return;
    }
    res.json({ name, content: fs.readFileSync(p, 'utf-8') });
  });

  if (process.env.NODE_ENV !== 'production') {
    const vite = await createViteServer({
      server: { middlewareMode: true },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  } else {
    app.use(express.static(path.join(ROOT_DIR, 'dist')));
  }

  app.listen(3000, '0.0.0.0', () => {
    console.log('ProcessWeaver server listening on http://localhost:3000');
  });
}

startServer().catch((err) => {
  console.error(err);
  process.exit(1);
});
