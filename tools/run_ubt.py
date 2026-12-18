"""Run UnrealBuildTool with UBA state confined to the active checkout.

Runs sharing one engine are serialized around UBT's generated environment
XmlConfig file, including UAT and scheduled/nightly callers.
"""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys
from typing import Mapping, Sequence

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import commit_charge  # noqa: E402
import uba_workspace  # noqa: E402
import ue_engine  # noqa: E402
import windows_batch  # noqa: E402


REPO = Path(__file__).resolve().parents[1]
_INTERNAL = "--mattekar-run-ubt-worker"


def runubt_path(repo: os.PathLike[str] | str) -> Path:
    return (ue_engine.engine_root(repo) / "Engine" / "Build" / "BatchFiles"
            / "RunUBT.bat")


def _project_dir(args: Sequence[str]) -> Path | None:
    for arg in args:
        text = str(arg)
        if text.lower().startswith("-project="):
            return Path(os.path.abspath(text.split("=", 1)[1].strip('"'))).parent
    return None


def check_fsr_binaries(args: Sequence[str]) -> None:
    """Refuse a -project build whose checkout has the vendored FSR plugin but not its signed
    DLLs. They are gitignored (fetched, not committed), so a fresh git worktree lacks them and
    the link fails late with LNK1181 on amd_fidelityfx_loader_dx12.lib (#2048)."""
    project = _project_dir(args)
    if project is None:
        return
    from third_party_plugins import FSR_SIGNEDBIN_REL
    fsr = project / "Plugins" / "third_party" / "AMD" / "FSR"
    signedbin = fsr.joinpath(*FSR_SIGNEDBIN_REL.split("/"))
    if fsr.is_dir() and not (signedbin / "amd_fidelityfx_loader_dx12.lib").is_file():
        tools = project.parent / "tools" / "third_party_plugins.py"
        raise FileNotFoundError(
            f"the AMD FSR signed DLLs are missing from {signedbin} (gitignored, so a fresh "
            f"worktree lacks them); install the pinned files with: py {tools} fetch-fsr")


def check_xess_sdk(args: Sequence[str]) -> None:
    """Refuse a -project build whose checkout has the vendored XeSS plugin but not its
    fetched Intel SDK (headers, import libs, DLLs): gitignored like the FSR DLLs, so a fresh
    worktree lacks them and the compile fails late on a missing xess header."""
    project = _project_dir(args)
    if project is None:
        return
    xess = project / "Plugins" / "third_party" / "Intel" / "XeSS"
    header = xess / "Source" / "XeSSSDK" / "inc" / "xess" / "xess.h"
    if (xess / "XeSS.uplugin").is_file() and not header.is_file():
        tools = project.parent / "tools" / "third_party_plugins.py"
        raise FileNotFoundError(
            f"the Intel XeSS SDK is missing from {xess} (gitignored, so a fresh worktree lacks "
            f"it); install the pinned files with: py {tools} fetch-xess")


def fetch_missing_plugin_files(args: Sequence[str]) -> None:
    """Fetch the pinned FSR DLLs and XeSS SDK when this checkout's -project build lacks them, as
    a fresh git worktree does. third_party_plugins installs into its own checkout, so another
    checkout's project is left to the checks below. A failed fetch (offline, say) stops the build
    here, naming the command to run: a partial install could pass the checks and fail late."""
    project = _project_dir(args)
    if project is None or project.parent.resolve() != REPO.resolve():
        return
    import third_party_plugins
    for check, fetch in ((check_fsr_binaries, third_party_plugins.fetch_fsr),
                         (check_xess_sdk, third_party_plugins.fetch_xess)):
        try:
            check(args)
        except FileNotFoundError as missing:
            try:
                fetch()
            except (Exception, SystemExit) as exc:  # the download helper exits on failure
                raise FileNotFoundError(f"fetching them failed ({exc}); {missing}") from None


def invocation(repo: os.PathLike[str] | str, args: Sequence[str],
               runubt: os.PathLike[str] | str | None = None,
               base_environment: Mapping[str, str] | None = None
               ) -> tuple[list[str], dict[str, str]]:
    repo_path = Path(os.path.abspath(repo))
    env = uba_workspace.environment(repo_path, base_environment)
    batch = (Path(os.path.abspath(runubt)) if runubt is not None
             else runubt_path(repo_path))
    if not batch.is_file():
        raise FileNotFoundError(f"batch file not found at {batch}")
    if any(str(arg).lower().startswith("-ubarootdir") for arg in args):
        raise ValueError("run_ubt owns -UBARootDir; do not override it")
    fetch_missing_plugin_files(args)
    check_fsr_binaries(args)
    check_xess_sdk(args)
    worker = Path(__file__).resolve()
    return [sys.executable, str(worker), _INTERNAL, str(repo_path), str(batch),
            *map(str, args)], env


def _run_batch(repo: Path, batch: Path, args: Sequence[str]) -> int:
    env = uba_workspace.environment(repo)
    if any(str(arg).lower().startswith("-ubarootdir") for arg in args):
        raise ValueError("run_ubt owns -UBARootDir; do not override it")
    forced_args = [*args, uba_workspace.command_argument(repo)]
    command = windows_batch.command(batch, forced_args, env)
    uba_root = Path(env["UBA_ROOT"])
    uba_root.mkdir(parents=True, exist_ok=True)
    print(f"[ubt] UBA_ROOT={uba_root}", flush=True)
    commit_charge.warn()
    engine = batch.parents[3]
    with ue_engine.config_lock(engine):
        return subprocess.run(command, cwd=repo, env=env,
                              check=False).returncode


def run(args: Sequence[str], repo: os.PathLike[str] | str = REPO,
        runubt: os.PathLike[str] | str | None = None) -> int:
    command, env = invocation(repo, args, runubt=runubt)
    uba_root = Path(env["UBA_ROOT"])
    uba_root.mkdir(parents=True, exist_ok=True)
    return subprocess.run(command, cwd=os.path.abspath(repo), env=env,
                          check=False).returncode


def main(argv: Sequence[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    if args and args[0] == _INTERNAL:
        if len(args) < 3:
            print("run_ubt: malformed internal invocation", file=sys.stderr)
            return 2
        try:
            return _run_batch(Path(args[1]), Path(args[2]), args[3:])
        except (OSError, ValueError) as exc:
            print(f"run_ubt: {exc}", file=sys.stderr)
            return 2
    if not args:
        print("usage: py tools/run_ubt.py <RunUBT arguments...>", file=sys.stderr)
        return 2
    try:
        return run(args)
    except (OSError, ValueError) as exc:
        print(f"run_ubt: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
