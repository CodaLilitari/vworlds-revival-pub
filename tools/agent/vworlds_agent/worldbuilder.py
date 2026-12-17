"""Declarative multi-room V-Worlds world & asset builder.

Builds procedural 24-bit BMP textures, DX6 text (.x) 3D models, optional 27-frame
`.spr`/`.gif` sprite avatars, and populates Rooms, Boundaries, Artifacts, and
Portals into any connected V-Worlds Session (either real COM or `--fake`).
"""
from __future__ import annotations

import os
from typing import Any, Dict, List, Optional

from . import spritegen, xmesh


def build_world_from_spec(
    session,
    spec: Dict[str, Any],
    assets_dir: Optional[str] = None,
    geometry_prefix: str = "",
    avatar_dir: Optional[str] = None,
    save: bool = False,
) -> Dict[str, Any]:
    """Generate assets and populate a connected V-Worlds session from a spec dict.

    spec keys:
      textures: {key: {"pattern": ..., "file": "name.bmp", "width": 128, "height": 128, "seed": 101}}
      meshes:   {key: {"kind": ..., "file": "name.x", "texture": tex_key_or_filename, ...}}
      avatar:   {"name": "vespera", "colors": {...}, "save_sheet": "...png"} (optional)
      rooms:    [{"name", "description", "default", "default_position", "boundary",
                  "height_lower", "height_upper", "things": [...], "portals": [...]}]
      portal_links: [["PortalA", "PortalB"], ...]   (bidirectional links by default)
      default_sprite: "vespera.spr" (optional)
    """
    generated_textures: Dict[str, str] = {}
    generated_meshes: Dict[str, str] = {}
    mesh_rel_paths: Dict[str, str] = {}

    if assets_dir:
        os.makedirs(assets_dir, exist_ok=True)
    prefix = geometry_prefix.replace("/", "\\").rstrip("\\")

    def _rel_geom(filename: str) -> str:
        if prefix:
            return f"{prefix}\\{filename}"
        return filename

    # 1. Procedural 24-bit BMP textures
    for key, tcfg in (spec.get("textures") or {}).items():
        if not assets_dir:
            raise ValueError("assets_dir is required when spec defines 'textures'")
        fname = tcfg.get("file") or f"{key}.bmp"
        out_path = os.path.join(assets_dir, fname)
        xmesh.generate_bmp_texture(
            pattern=tcfg["pattern"],
            out_path=out_path,
            width=int(tcfg.get("width", 128)),
            height=int(tcfg.get("height", 128)),
            seed=int(tcfg.get("seed", 101)),
        )
        generated_textures[key] = fname

    # 2. DX6 text (.x) 3D models referencing sibling textures
    for key, mcfg in (spec.get("meshes") or {}).items():
        if not assets_dir:
            raise ValueError("assets_dir is required when spec defines 'meshes'")
        fname = mcfg.get("file") or f"{key}.x"
        params = dict(mcfg)
        kind = params.pop("kind")
        params.pop("file", None)
        params.setdefault("name", key)
        for tex_param in ("texture", "cap_texture", "top_texture"):
            val = params.get(tex_param)
            if val and val in generated_textures:
                params[tex_param] = generated_textures[val]
        mesh = xmesh.build_mesh_by_kind(kind, **params)
        mesh_path = mesh.save(os.path.join(assets_dir, fname))
        generated_meshes[key] = mesh_path
        mesh_rel_paths[key] = _rel_geom(fname)

    # 3. Optional 27-frame V-Worlds sprite avatar (.spr + .gif + t*.gif)
    avatar_report = None
    av_cfg = spec.get("avatar")
    if av_cfg:
        target_av_dir = av_cfg.get("out_dir") or avatar_dir or assets_dir
        if not target_av_dir:
            raise ValueError("avatar_dir or assets_dir is required when spec defines 'avatar'")
        avatar_report = spritegen.generate_sprite_avatar(
            out_dir=target_av_dir,
            name=av_cfg.get("name", "vespera"),
            colors=av_cfg.get("colors"),
            save_sheet=av_cfg.get("save_sheet"),
        )

    # Optional default sprite registration on World.Global
    default_sprite = spec.get("default_sprite") or (
        f"{avatar_report['name']}.spr" if avatar_report else None
    )
    if default_sprite and hasattr(session.backend, "set_default_sprite"):
        session.backend.set_default_sprite(default_sprite)

    # 4. Rooms, boundaries, artifacts, and portals
    rooms_created: List[str] = []
    things_created: List[str] = []
    portals_created: List[str] = []

    for rcfg in spec.get("rooms") or []:
        rname = rcfg["name"]
        session.create_room(
            name=rname,
            description=rcfg.get("description", ""),
            geometry=rcfg.get("geometry", ""),
            default_position=rcfg.get("default_position"),
            boundary=rcfg.get("boundary"),
            height_lower=float(rcfg.get("height_lower", 0.0)),
            height_upper=float(rcfg.get("height_upper", 8.0)),
            make_default=bool(rcfg.get("default", False)),
        )
        rooms_created.append(rname)

        for tcfg in rcfg.get("things") or []:
            geom = tcfg.get("geometry", "")
            if geom in mesh_rel_paths:
                geom = mesh_rel_paths[geom]
            session.create_thing(
                name=tcfg["name"],
                room=rname,
                exemplar=tcfg.get("exemplar", "Artifact"),
                geometry=geom,
                position=tcfg.get("position", [0.0, 0.0, 0.0]),
                direction=tcfg.get("direction", [0.0, 0.0, 1.0]),
                description=tcfg.get("description", ""),
            )
            things_created.append(tcfg["name"])

        for pcfg in rcfg.get("portals") or []:
            geom = pcfg.get("geometry", "")
            if geom in mesh_rel_paths:
                geom = mesh_rel_paths[geom]
            session.create_portal(
                name=pcfg["name"],
                room=rname,
                destination=pcfg.get("destination"),
                geometry=geom,
                position=pcfg.get("position", [0.0, 0.0, 0.0]),
                direction=pcfg.get("direction", [0.0, 0.0, 1.0]),
                entry_point=pcfg.get("entry_point"),
                entry_orientation=pcfg.get("entry_orientation"),
                entry_radius=float(pcfg.get("entry_radius", 1.5)),
                description=pcfg.get("description", ""),
            )
            portals_created.append(pcfg["name"])

    # 5. Wire bidirectional (or directional) portal links
    links_wired = []
    for link in spec.get("portal_links") or []:
        if len(link) >= 2:
            a, b = str(link[0]), str(link[1])
            bidir = bool(link[2]) if len(link) >= 3 else True
            session.backend.link_portal(a, b)
            links_wired.append([a, b])
            if bidir:
                session.backend.link_portal(b, a)
                links_wired.append([b, a])

    saved = False
    if save:
        session.save_world()
        saved = True

    return {
        "textures": sorted(generated_textures.values()),
        "meshes": sorted(os.path.basename(p) for p in generated_meshes.values()),
        "mesh_paths": generated_meshes,
        "avatar": avatar_report,
        "rooms": rooms_created,
        "things": things_created,
        "portals": portals_created,
        "portal_links": links_wired,
        "saved": saved,
    }
