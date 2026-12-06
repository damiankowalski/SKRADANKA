"""The page's queue: requests wait in order and one worker thread runs them, one mflux process at a time."""

from __future__ import annotations

import datetime
import itertools
import threading
from collections import deque

from . import runner
from .store import Store, StoreError

LOG_LINES = 60


class Job:
    _ids = itertools.count(1)

    def __init__(self, run: dict):
        self.id = next(self._ids)
        self.run = run
        self.state = "queued"  # queued, running, done, failed, cancelled
        self.step = None
        self.image = 0
        self.log: deque[str] = deque(maxlen=LOG_LINES)
        self.outputs: list[str] = []
        self.error = ""
        self.created = datetime.datetime.now().isoformat(timespec="seconds")
        self.started = None
        self.ended = None
        self.process = None
        self.cancel_requested = False

    def to_json(self) -> dict:
        return {
            "id": self.id, "label": self.run["label"], "op": self.run["op"], "state": self.state,
            "count": len(self.run["seeds"]), "image": self.image, "step": self.step,
            "log": list(self.log)[-12:], "outputs": self.outputs, "error": self.error,
            "created": self.created, "started": self.started, "ended": self.ended,
        }


class JobQueue:
    def __init__(self, config: dict, store: Store, execute=runner.execute):
        self.config = config
        self.store = store
        self.execute = execute
        self.jobs: list[Job] = []
        self.lock = threading.Lock()
        self.wake = threading.Condition(self.lock)
        self.thread = threading.Thread(target=self._work, daemon=True, name="artstudio-queue")
        self.thread.start()

    def submit(self, params: dict) -> Job:
        run = runner.prepare(params, self.config, self.store)
        with self.lock:
            job = Job(run)
            self.jobs.append(job)
            self.jobs = [j for j in self.jobs if j.state in ("queued", "running")] + \
                [j for j in self.jobs if j.state not in ("queued", "running")][-20:]
            self.wake.notify()
        return job

    def cancel(self, job_id: int) -> Job:
        with self.lock:
            job = next((j for j in self.jobs if j.id == job_id), None)
            if job is None:
                raise StoreError(f"nie ma zadania {job_id}")
            job.cancel_requested = True
            if job.state == "queued":
                job.state = "cancelled"
            elif job.state == "running" and job.process and job.process.poll() is None:
                job.process.terminate()
            return job

    def snapshot(self) -> list[dict]:
        with self.lock:
            return [job.to_json() for job in self.jobs]

    def _next(self) -> Job:
        with self.lock:
            while True:
                job = next((j for j in self.jobs if j.state == "queued"), None)
                if job:
                    job.state = "running"
                    job.started = datetime.datetime.now().isoformat(timespec="seconds")
                    return job
                self.wake.wait()

    def _work(self) -> None:
        while True:
            job = self._next()

            def on_line(text, job=job):
                job.log.append(text)
                found = runner.progress(text)
                if found:
                    job.step = found
                if "Image saved" in text:
                    job.image = min(job.image + 1, len(job.run["seeds"]))
                    job.step = None

            def on_process(process, job=job):
                job.process = process

            try:
                records = self.execute(job.run, self.config, self.store, on_line=on_line, on_process=on_process,
                                       cancelled=lambda job=job: job.cancel_requested)
                job.outputs = [record["id"] for record in records]
                job.state = "done"
                job.image = len(job.run["seeds"])
            except StoreError as error:
                job.state = "cancelled" if job.cancel_requested else "failed"
                job.error = "" if job.cancel_requested else str(error)
            except Exception as error:  # noqa: BLE001: a broken run must never stop the queue
                job.state = "failed"
                job.error = f"{type(error).__name__}: {error}"
            job.process = None
            job.ended = datetime.datetime.now().isoformat(timespec="seconds")
