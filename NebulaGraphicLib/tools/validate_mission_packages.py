"""Validate the historical NebulaMission content packages using only Python's stdlib."""

from __future__ import annotations

import json
import re
import sys
from datetime import datetime, timezone
from pathlib import Path
from urllib.parse import urlparse


CONTENT_ROOT = Path(__file__).resolve().parents[1]
MISSION_ROOT = CONTENT_ROOT / "Missions"
EXPECTED = {
    "Apollo17": ("apollo-17", "Apollo 17"),
    "Crew1": ("spacex-crew-1", "Crew-1"),
    "ArtemisII": ("artemis-ii", "Artemis II"),
}
UTC_PATTERN = re.compile(r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(?:\.\d+)?Z$")


class ValidationError(Exception):
    pass


def parse_utc(value: object, where: str) -> datetime:
    if not isinstance(value, str) or not UTC_PATTERN.fullmatch(value):
        raise ValidationError(f"{where}: UTC must be ISO-8601 and end in Z")
    try:
        return datetime.fromisoformat(value[:-1] + "+00:00").astimezone(timezone.utc)
    except ValueError as error:
        raise ValidationError(f"{where}: invalid UTC timestamp {value!r}") from error


def require_string(value: object, where: str) -> str:
    if not isinstance(value, str) or not value.strip():
        raise ValidationError(f"{where}: expected a non-empty string")
    return value


def validate(path: Path, expected_id: str, title_prefix: str) -> list[str]:
    try:
        mission = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as error:
        raise ValidationError(f"{path.relative_to(CONTENT_ROOT)}: {error}") from error

    if mission.get("format") != "NebulaMission 1":
        raise ValidationError(f"{path}: unsupported format")
    if mission.get("id") != expected_id:
        raise ValidationError(f"{path}: expected id {expected_id!r}")
    if mission.get("runtime", {}).get("status") != "data-only":
        raise ValidationError(f"{path}: runtime status must disclose data-only packages")

    window = mission.get("missionWindowUtc", {})
    mission_start = parse_utc(window.get("start"), f"{path.name}.missionWindowUtc.start")
    mission_end = parse_utc(window.get("end"), f"{path.name}.missionWindowUtc.end")
    if mission_end <= mission_start:
        raise ValidationError(f"{path}: mission window end must follow start")

    sources = mission.get("sources")
    if not isinstance(sources, list) or not sources:
        raise ValidationError(f"{path}: sources must be a non-empty list")
    source_ids: set[str] = set()
    for index, source in enumerate(sources):
        sid = require_string(source.get("id"), f"source[{index}].id")
        if sid in source_ids:
            raise ValidationError(f"{path}: duplicate source id {sid!r}")
        source_ids.add(sid)
        parsed = urlparse(require_string(source.get("url"), f"source[{index}].url"))
        if parsed.scheme != "https" or not parsed.netloc:
            raise ValidationError(f"{path}: source {sid!r} must use an HTTPS URL")

    chapters = mission.get("chapters")
    if not isinstance(chapters, list) or len(chapters) != 6:
        raise ValidationError(f"{path}: expected exactly six chapters")
    seen_chapter_ids: set[str] = set()
    previous_end = mission_start
    chapter_titles: list[str] = []
    for index, chapter in enumerate(chapters, 1):
        where = f"{path.name}.chapters[{index}]"
        chapter_id = require_string(chapter.get("id"), f"{where}.id")
        if chapter_id in seen_chapter_ids:
            raise ValidationError(f"{path}: duplicate chapter id {chapter_id!r}")
        seen_chapter_ids.add(chapter_id)
        title = require_string(chapter.get("title"), f"{where}.title")
        if not title.startswith(f"{title_prefix} Bölüm {index} —"):
            raise ValidationError(f"{path}: chapter {index} title must start with {title_prefix!r} and its section number")
        chapter_titles.append(title)

        start = parse_utc(chapter.get("startUtc"), f"{where}.startUtc")
        end = parse_utc(chapter.get("endUtc"), f"{where}.endUtc")
        if start != previous_end:
            raise ValidationError(f"{path}: chapter {index} must start where the previous window ended")
        if end <= start:
            raise ValidationError(f"{path}: chapter {index} end must follow start")
        previous_end = end

        require_string(chapter.get("objective"), f"{where}.objective")
        tasks = chapter.get("tasks")
        if not isinstance(tasks, list) or not tasks:
            raise ValidationError(f"{path}: chapter {index} needs at least one task")
        for task_index, task in enumerate(tasks):
            require_string(task, f"{where}.tasks[{task_index}]")

        events = chapter.get("events")
        if not isinstance(events, list):
            raise ValidationError(f"{path}: chapter {index} events must be a list")
        previous_event = start
        for event_index, event in enumerate(events):
            event_where = f"{where}.events[{event_index}]"
            at = parse_utc(event.get("atUtc"), f"{event_where}.atUtc")
            if at < start or at > end:
                raise ValidationError(f"{path}: event falls outside chapter {index}")
            if at < previous_event:
                raise ValidationError(f"{path}: events in chapter {index} are not chronologically ordered")
            previous_event = at
            require_string(event.get("label"), f"{event_where}.label")
            source_id = require_string(event.get("sourceId"), f"{event_where}.sourceId")
            if source_id not in source_ids:
                raise ValidationError(f"{path}: event references unknown source {source_id!r}")

    if previous_end != mission_end:
        raise ValidationError(f"{path}: chapter windows do not cover the mission window")

    trajectory = mission.get("trajectory", {})
    fidelity = trajectory.get("fidelity")
    if fidelity not in {"event-timeline", "partial-flight-ephemeris"}:
        raise ValidationError(f"{path}: trajectory fidelity is missing or overstated")
    require_string(trajectory.get("notes"), f"{path.name}.trajectory.notes")
    if fidelity == "partial-flight-ephemeris":
        asset = require_string(trajectory.get("pathAsset"), f"{path.name}.trajectory.pathAsset")
        if Path(asset).is_absolute() or ".." in Path(asset).parts:
            raise ValidationError(f"{path}: ephemeris asset must stay under the content root")
        if not (CONTENT_ROOT / asset).is_file():
            raise ValidationError(f"{path}: referenced ephemeris asset not found: {asset}")
        coverage_start = parse_utc(trajectory.get("coverageStartUtc"), f"{path.name}.trajectory.coverageStartUtc")
        coverage_end = parse_utc(trajectory.get("coverageEndUtc"), f"{path.name}.trajectory.coverageEndUtc")
        if not mission_start <= coverage_start < coverage_end <= mission_end:
            raise ValidationError(f"{path}: ephemeris coverage must be a subset of the mission window")

    for index, model in enumerate(mission.get("vehicleModels", [])):
        vehicle = require_string(model.get("vehicle"), f"vehicleModels[{index}].vehicle")
        status = model.get("status")
        file_ref = model.get("file")
        if status == "in-project":
            file_ref = require_string(file_ref, f"vehicleModels[{index}].file")
            if Path(file_ref).is_absolute() or ".." in Path(file_ref).parts:
                raise ValidationError(f"{path}: model path for {vehicle} must stay under the content root")
            if not (CONTENT_ROOT / file_ref).is_file():
                raise ValidationError(f"{path}: model for {vehicle} not found: {file_ref}")
        elif file_ref is not None:
            raise ValidationError(f"{path}: source-only or missing models must not claim a local file")

    return chapter_titles


def main() -> int:
    failures = 0
    for folder, (mission_id, prefix) in EXPECTED.items():
        path = MISSION_ROOT / folder / "mission.json"
        try:
            titles = validate(path, mission_id, prefix)
        except ValidationError as error:
            failures += 1
            print(f"HATA: {error}")
        else:
            print(f"OK: {path.relative_to(CONTENT_ROOT)} — {len(titles)} bölüm")
            for title in titles:
                print(f"  - {title}")
    if failures:
        print(f"Başarısız paket: {failures}")
        return 1
    print("Üç görev paketi geçerli.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
