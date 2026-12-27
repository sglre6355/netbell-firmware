"""Extension of idf.py: hands NETBELL_SIGNING_KEY to CMake, which then runs again when it changes."""

import os


def action_extensions(base_actions, project_path):
    def pass_signing_key(ctx, global_args, tasks):
        key = os.environ.get("NETBELL_SIGNING_KEY", "")
        path = os.path.abspath(os.path.expanduser(key)) if key else ""
        global_args.define_cache_entry.append(f"NETBELL_SIGNING_KEY={path}")

    return {"version": "1", "global_action_callbacks": [pass_signing_key]}
