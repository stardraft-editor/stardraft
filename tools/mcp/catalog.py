"""MCP tool schemas and the corresponding stardraft-cli serve requests."""

from dataclasses import dataclass
from typing import Any

from mcp.types import Tool

STRING = {"type": "string", "minLength": 1, "pattern": r"^[^\x00]+$"}
FLAG = {"type": "boolean"}
NUMBER = {"type": "number"}
COUNT = {"type": "integer", "minimum": 1, "maximum": 2147483647}
GAS_WORKERS = {"type": "integer", "minimum": 1, "maximum": 60}
CHANGE = {"type": "integer", "minimum": 0, "maximum": 9007199254740991}
OPERATIONS = {
    "type": "array", "minItems": 1,
    "items": {"type": "object", "required": ["op"], "properties": {"op": STRING}},
}
MAP_PARTS = (
    "summary units doodads sprites locations players forces terrain terrains unit-types "
    "doodad-types triggers briefings files unit-settings upgrade-settings tech-settings "
    "switches strings sounds pathing distances walk fog terrain-protection"
).split()


def described(schema: dict, description: str) -> dict:
    return {**schema, "description": description}


def enum(*choices: str) -> dict:
    return {"type": "string", "enum": list(choices)}


def coordinates(count: int) -> dict:
    return {"type": "array", "items": NUMBER, "minItems": count, "maxItems": count}


MAP = described(STRING, "Map file (.scm, .scx, .chk) or its existing .work directory.")
PROJECT = described(STRING, "EUD project folder or its project.stardraft file.")
CAMPAIGN = described(STRING, "Campaign folder or its campaign.json file.")
FOLDER = described(STRING, "Local directory path.")
MAP_OPTIONS = {
    "type": "object",
    "additionalProperties": False,
    "properties": {
        "units_anywhere": FLAG, "stacking": FLAG, "resource_distance": FLAG,
        "mirrors": {"type": "array", "items": enum(
            "left_right", "top_bottom", "diagonal", "anti_diagonal",
            "iso_diagonal", "iso_anti_diagonal",
        )},
        "turns": {"type": "integer", "enum": [1, 2, 4]},
        "iso_turns": FLAG, "stable_turns": FLAG,
        "turn_scale": {"type": "integer", "enum": [0, 1, 2]},
    },
}


def cli_word(value: Any) -> str:
    if isinstance(value, list):
        return ",".join(str(item) for item in value)
    return str(value)


@dataclass(frozen=True)
class Command:
    tool: Tool
    verb: str
    positionals: tuple[str, ...]
    options: tuple[str, ...]
    operations: bool

    def request(self, arguments: dict, install: str | None) -> dict:
        argv = [self.verb]
        if install:
            argv.append(f"--install={install}")
        for key in self.options:
            if key not in arguments:
                continue
            value = arguments[key]
            option = "--" + key.replace("_", "-")
            if isinstance(value, bool):
                if value:
                    argv.append(f"{option}=")
            else:
                argv.append(f"{option}={cli_word(value)}")
        if self.tool.name == "map_remove_file":
            argv.append("--remove")
        if self.tool.name == "feedback_preview":
            argv.append("--dry-run")
        # Tell the CLI where options end even if a path or a name begins with "-".
        argv.append("--")
        for key in self.positionals:
            if key not in arguments:
                continue
            value = arguments[key]
            if isinstance(value, list):
                argv.extend(value)
            else:
                argv.append(cli_word(value))
        request: dict[str, Any] = {"argv": argv}
        if self.operations:
            ops = arguments["ops"]
            request["ops"] = {"ops": ops, "options": arguments["options"]} if "options" in arguments else ops
        return request


def command(
    name: str, verb: str, description: str, *,
    positional: dict[str, dict] | None = None,
    optional_positional: dict[str, dict] | None = None,
    options: dict[str, dict] | None = None,
    required_options: tuple[str, ...] = (),
    operations: bool = False,
    edit_options: bool = False,
    read_only: bool = False,
    destructive: bool = True,
    **schema_rules: Any,
) -> Command:
    positional = positional or {}
    optional_positional = optional_positional or {}
    options = options or {}
    properties = {**positional, **optional_positional, **options}
    required = [*positional, *required_options]
    if operations:
        properties["ops"] = OPERATIONS
        required.append("ops")
    if edit_options:
        properties["options"] = MAP_OPTIONS
    schema = {
        "type": "object", "properties": properties, "required": required,
        "additionalProperties": False, **schema_rules,
    }
    tool = Tool(
        name=name, description=description, inputSchema=schema,
        annotations={"readOnlyHint": read_only, "destructiveHint": destructive},
    )
    return Command(tool, verb, (*positional, *optional_positional), tuple(options), operations)


COMMANDS = {item.tool.name: item for item in (
    command("map_operations", "ops", "List map edit operations and their parameters.", read_only=True),
    command("classic_trigger_types", "trigger-types", "List classic trigger conditions and actions with their parameters.", read_only=True),
    command("eud_trigger_blocks", "trigger-blocks", "List EUD trigger blocks and argument types.", read_only=True),
    command("map_new", "new", "Create a StarCraft map.", positional={"map": MAP},
            options={"size": coordinates(2), "tileset": STRING, "terrain": STRING, "force": FLAG}),
    command("map_generate", "new", "Generate a seeded melee, scenario or RPG map.",
            positional={"map": MAP}, required_options=("generate",),
            options={
                "generate": described(STRING, "Seed number as text or a StarDraft seed code."),
                "size": coordinates(2), "template": enum("melee", "scenario", "rpg"),
                "tileset": STRING, "terrain": STRING, "symmetry": STRING, "world": enum("fields", "islands"),
                "players": COUNT, "bases": COUNT, "starts": COUNT, "choke": COUNT, "areas": COUNT,
                "towns": COUNT, "corridor": COUNT, "coast": FLAG, "resources": FLAG, "force": FLAG,
                **{name: {"type": "integer"} for name in (
                    "rush", "openness", "height", "water", "doodads", "land_scale", "edges", "detail", "roughness",
                )},
            }),
    command("map_open", "open", "Open a working copy for edits. Set reopen to reload from disk and replace that working copy.",
            positional={"map": MAP}, options={"reopen": FLAG}),
    command("map_status", "status", "Read the working copy's change number, history and unsaved state.",
            positional={"map": MAP}, read_only=True),
    command("map_get", "get", "Inspect parts of a map. Positions are map pixels and each tile is 32 pixels.",
            positional={"map": MAP}, optional_positional={"parts": {"type": "array", "items": enum(*MAP_PARTS)}},
            options={"step": described(COUNT, "Terrain sample spacing in pixels."),
                     "all": described(FLAG, "Include settings that use game defaults."), "find": STRING}, read_only=True),
    command("map_apply", "apply", "Apply edits together as one undo step. Call map_operations to discover op names and fields. "
            "Use expect with the change number from map_status to reject a stale edit. Save separately with map_save.",
            positional={"map": MAP}, options={"expect": CHANGE, "dry_run": FLAG, "label": STRING},
            operations=True, edit_options=True),
    command("map_undo", "undo", "Undo one or more map edits.", positional={"map": MAP}, options={"steps": COUNT}),
    command("map_redo", "redo", "Redo one or more map edits.", positional={"map": MAP}, options={"steps": COUNT}),
    command("map_save", "save", "Save working changes. Set to to export to a different file. "
            "Force permits overwriting an externally changed source. Anyway permits saving map check failures.",
            positional={"map": MAP}, options={"to": STRING, "force": FLAG, "anyway": FLAG}),
    command("map_close", "close", "Close the working copy. Discard permits removal of unsaved changes.",
            positional={"map": MAP}, options={"discard": FLAG}),
    command("map_check", "check", "Check start locations and playability.", positional={"map": MAP}, read_only=True),
    command("map_render", "render", "Render a map or an area and return a PNG that a vision-capable agent can inspect. "
            "Supply out to also keep the PNG on disk.",
            positional={"map": MAP}, options={
                "out": STRING, "area": coordinates(4), "center": coordinates(2), "size": coordinates(2),
                "zoom": NUMBER, "grid": COUNT, "locations": FLAG, "no_units": FLAG, "no_sprites": FLAG,
            }, **{"not": {"required": ["area", "center"]}}),
    command("map_add_file", "add-file", "Add a local file such as a WAV to the working map archive. This is separate from edit history.",
            positional={"map": MAP, "name": described(STRING, "Path within the map archive."), "file": STRING}),
    command("map_remove_file", "add-file", "Remove an entry from the working map archive.",
            positional={"map": MAP, "name": STRING}),
    command("dynamic_compile", "dynamic-compile", "Compile a LangUMS source against a classic map and write the output map.",
            positional={"map": MAP, "source": STRING}, options={"out": STRING, "text": FLAG, "runner_only": FLAG},
            required_options=("out",)),
    command("dynamic_text", "dynamic-text", "Read compiled dynamic triggers as classic trigger text.",
            positional={"map": MAP}, options={"all": FLAG}, read_only=True),
    command("project_new", "project-new", "Create an EUD project and copy in a source map.",
            positional={"folder": FOLDER, "name": STRING, "map": MAP}, destructive=False),
    command("project_import_scan", "import", "Inspect what can be imported from an EUD Editor or euddraft project.",
            positional={"file": STRING}, options={"build": FOLDER}, read_only=True),
    command("project_import", "import", "Import an EUD Editor or euddraft project into a new StarDraft project.",
            positional={"file": STRING, "folder": FOLDER, "name": STRING}, options={"map": MAP}, destructive=False),
    command("project_get", "project", "Read project scripts, flags and plugins, or the lines of a section.",
            positional={"project": PROJECT}, options={"section": STRING}, read_only=True),
    command("project_apply", "project-apply", "Batch-edit project scripts, plugins and flags. Supported ops include add_script, "
            "link_script, remove_section, move_script, set_section, set_plugin, set_flags and set_output.",
            positional={"project": PROJECT}, operations=True),
    command("project_data", "project-data", "Inspect game data tables, an entry or project strings.",
            positional={"project": PROJECT}, optional_positional={"table": STRING},
            options={"entry": CHANGE, "index": CHANGE}, read_only=True),
    command("project_data_apply", "project-data-apply", "Batch-edit game data. Ops include set_field, reset_field, set_string, "
            "reset_string, set_buttons, set_requirements and set_unit_look.",
            positional={"project": PROJECT}, operations=True),
    command("project_triggers", "project-triggers", "Inspect EUD triggers or one node by its dotted path.",
            positional={"project": PROJECT}, options={"path": STRING}, read_only=True),
    command("project_triggers_apply", "project-triggers-apply", "Batch-edit EUD trigger folders, variables and blocks. "
            "Use project_triggers to find node paths and eud_trigger_blocks to find block types.",
            positional={"project": PROJECT}, operations=True),
    command("project_check", "check", "Check an EUD project and its trigger blocks.",
            positional={"project": PROJECT}, read_only=True),
    command("project_build", "project-build", "Compile a local EUD project with euddraft and return its output and build log.",
            positional={"project": PROJECT}, options={"anyway": FLAG}),
    command("campaign_new", "campaign-new", "Create a campaign with source and output directories.",
            positional={"folder": FOLDER, "name": STRING}, options={"source": FOLDER, "output": FOLDER},
            destructive=False),
    command("campaign_get", "campaign", "Read campaign maps, target and decisions.",
            positional={"campaign": CAMPAIGN}, read_only=True),
    command("campaign_apply", "campaign-apply", "Batch-edit a campaign. Ops include add_map, set_name, set_target, "
            "set_output, add_decision and remove_decision.", positional={"campaign": CAMPAIGN}, operations=True),
    command("campaign_build", "campaign-build", "Build campaign variants. Set check for validation only.",
            positional={"campaign": CAMPAIGN}, options={"map": MAP, "outcomes": STRING, "check": FLAG}),
    command("simulate_mining", "simulate-mining", "Simulate resource mining on a map.",
            positional={"map": MAP}, options={"minutes": NUMBER, "workers": STRING, "races": STRING,
                                               "base": coordinates(2), "gas": FLAG,
                                               "gas_workers": described(GAS_WORKERS, "Workers per gas source. Enables gas mining.")},
            read_only=True),
    command("simulate_combat", "simulate-combat", "Simulate combat between two armies on a map.",
            positional={"map": MAP}, options={"minutes": NUMBER, "a": STRING, "b": STRING, "at": coordinates(2), "gap": COUNT},
            required_options=("a", "b"), read_only=True),
    command("feedback_preview", "feedback", "Format a preview of a StarDraft feedback report.",
            positional={"text": STRING}, read_only=True),
)}
