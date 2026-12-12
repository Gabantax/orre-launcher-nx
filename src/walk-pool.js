'use strict';

// Parallel worker pool for making the game's Pokémon walk files (walk-worker.js), sized like the model converters
// (port.converterJobs: one a core up to 16, capped by available memory, or WALKS_JOBS when set).
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { Worker } = require('node:worker_threads');
const port = require('./port');
const walks = require('./walks');

function walkWorkerCount(jobCount, environment = process.env) {
  if (jobCount <= 1) return Math.max(0, jobCount);
  const explicit = Number(environment.WALKS_JOBS) || 0;
  const count = explicit > 0 ? Math.min(16, explicit) : port.converterJobs(os.cpus().length, port.availableMemory());
  return Math.max(1, Math.min(count, jobCount));
}

// Runs `jobs` across up to `workerCount` walk-worker.js threads using a dynamic chunk queue so heavy models never stall
// the tail, compiling `out` periodically and at the end off the main thread.
async function keepParallel({ jobs, folder, motions = null, out, workerCount = null, onProgress = null, activeWorkers = null }) {
  fs.mkdirSync(folder, { recursive: true });
  walks.tidy(folder);
  if (!jobs.length) return { made: 0, problems: 0, kept: out ? walks.compile(folder, out) : 0 };

  const count = Math.max(1, Math.min(workerCount || walkWorkerCount(jobs.length), jobs.length));
  const workerScript = path.join(__dirname, 'walk-worker.js');

  if (count === 1) {
    return new Promise((resolve, reject) => {
      const worker = new Worker(workerScript);
      activeWorkers?.add(worker);
      const cleanup = () => { activeWorkers?.delete(worker); worker.terminate().catch(() => {}); };
      worker.on('message', ({ error, result, done, total }) => {
        if (done !== undefined) { onProgress?.({ done, total }); return; }
        cleanup();
        if (error) reject(new Error(error)); else resolve(result);
      });
      worker.on('error', error => { cleanup(); reject(error); });
      worker.on('exit', code => {
        activeWorkers?.delete(worker);
        if (code !== 0) reject(new Error(`walk worker stopped with code ${code}`));
      });
      worker.postMessage({ id: 1, keep: jobs, folder, motions, out });
    });
  }

  // Dynamic work-stealing chunks: small enough to keep all workers busy to the end, large enough to avoid IPC overhead
  const chunkSize = jobs.length <= count * 2 ? 1 : 6;
  const queue = [];
  for (let i = 0; i < jobs.length; i += chunkSize) queue.push(jobs.slice(i, i + chunkSize));

  let made = 0, problems = 0, done = 0, lastCompiled = 0, compiling = false, lastTold = 0, reqId = 0;
  const pool = new Set();

  return new Promise((resolve, reject) => {
    let settled = false, live = count, inFlight = 0;
    const stopAll = () => {
      for (const w of pool) {
        activeWorkers?.delete(w);
        w.terminate().catch(() => {});
      }
      pool.clear();
    };
    const fail = error => {
      if (settled) return;
      settled = true;
      stopAll();
      reject(error);
    };
    const maybeFinish = worker => {
      if (settled || queue.length || inFlight > 0) return;
      if (compiling) return;
      if (out) {
        compiling = true;
        const id = ++reqId;
        worker._pending = { kind: 'final', id };
        worker.postMessage({ id, compile: true, folder, out });
      } else {
        settled = true;
        stopAll();
        resolve({ made, problems, kept: 0 });
      }
    };
    const dispatch = worker => {
      if (settled) return;
      if (out && !compiling && made - lastCompiled >= 40) {
        compiling = true;
        lastCompiled = made;
        const id = ++reqId;
        worker._pending = { kind: 'compile', id };
        worker.postMessage({ id, compile: true, folder, out });
        return;
      }
      if (queue.length) {
        const chunk = queue.shift();
        const id = ++reqId;
        inFlight++;
        worker._pending = { kind: 'chunk', id, chunk };
        worker.postMessage({ id, keep: chunk, folder, motions, out: null });
        return;
      }
      maybeFinish(worker);
    };

    for (let i = 0; i < count; i++) {
      const worker = new Worker(workerScript);
      pool.add(worker);
      activeWorkers?.add(worker);
      worker._pending = null;
      worker.on('message', ({ id, error, result }) => {
        if (settled) return;
        const pending = worker._pending;
        if (!pending || pending.id !== id) return;
        worker._pending = null;
        if (error) {
          if (pending.kind === 'chunk') {
            inFlight--;
            problems += pending.chunk.length;
            done += pending.chunk.length;
            dispatch(worker);
          } else {
            compiling = false;
            fail(new Error(error));
          }
          return;
        }
        if (pending.kind === 'final') {
          settled = true;
          stopAll();
          resolve({ made, problems, kept: result.kept });
          return;
        }
        if (pending.kind === 'compile') {
          compiling = false;
          // If work finished while this periodic compile ran, trigger final compile if more were made
          if (!queue.length && inFlight === 0) {
            if (made === lastCompiled) {
              settled = true;
              stopAll();
              resolve({ made, problems, kept: result.kept });
            } else {
              maybeFinish(worker);
            }
          } else {
            dispatch(worker);
          }
          return;
        }
        inFlight--;
        made += result.made || 0;
        problems += result.problems || 0;
        done += result.done || pending.chunk.length;
        const now = Date.now();
        if (now - lastTold >= 250 || done >= jobs.length) {
          lastTold = now;
          onProgress?.({ done, total: jobs.length });
        }
        dispatch(worker);
      });
      const onCrash = error => {
        if (!pool.delete(worker)) return;
        activeWorkers?.delete(worker);
        if (settled) return;
        const pending = worker._pending;
        worker._pending = null;
        live--;
        if (pending) {
          if (pending.kind === 'chunk') {
            inFlight--;
            // Re-queue unfinished chunk for remaining live workers (as make_pack.py retries on worker death)
            if (live > 0) queue.unshift(pending.chunk);
            else { fail(error); return; }
          } else {
            compiling = false;
            if (live <= 0) { fail(error); return; }
          }
        }
        if (live <= 0) {
          if (!queue.length && inFlight === 0) {
            settled = true;
            resolve({ made, problems, kept: out ? walks.compile(folder, out) : 0 });
          } else {
            fail(error);
          }
        } else {
          // Kick any idle worker to pick up re-queued work or run final compile
          for (const other of pool) if (!other._pending) { dispatch(other); break; }
        }
      };
      worker.on('error', onCrash);
      worker.on('exit', code => { if (code !== 0) onCrash(new Error(`walk worker stopped with code ${code}`)); else { pool.delete(worker); activeWorkers?.delete(worker); } });
      dispatch(worker);
    }
  });
}

module.exports = { walkWorkerCount, keepParallel };
