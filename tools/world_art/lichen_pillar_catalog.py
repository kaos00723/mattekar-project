"""Remastered stone meshes only. Native objects keep their source setup and effects."""
import hashlib
import json
from pathlib import Path

from tools.rendition import catalog_v1 as catalog
from tools.world_art.volcanic_vent_catalog import content_digest

SOURCE = Path(__file__).resolve().parents[2]/'ue/SourceArt/Mattekar/Rendition/WorldArt/LichenPillars'
ASSET_ROOT = '/Game/Mattekar/Rendition/WorldArt/LichenPillars'
RECIPE = 'mattekar-lichen-pillars-v1'
# The last two are animated floaters. Share the visual payload without
# aliasing native setup identity, collision, animation or default scripts.
ROUTES = {'020014A1':'balance','020014A2':'taper','020014A3':'column','020014B5':'low',
          '020015D8':'taper','020015D9':'low'}


def validate_source(source=SOURCE, *, allow_texture_pointers=False):
    payload = json.loads((source/'payload.json').read_bytes())
    if (payload.get('schema')!='mattekar.lichen-pillars.v1'
            or payload.get('provenance')!='ProjectAuthored' or payload.get('spdx_license')!='MIT'
            or payload.get('generated_collision')!='None'
            or payload.get('coordinate_system')!='UE-local-centimetres-clockwise'
            or payload.get('routes')!=ROUTES or set(payload.get('assets',{}))!=set(ROUTES.values())):
        raise ValueError('Invalid lichen pillar identity, license or routes')
    files = {name+'.mesh.json' for name in ROUTES.values()}
    files.update(('lichen.hlsl','lichen-pigment.png','lichen-relief.png'))
    if set(payload['files'])!=files:
        raise ValueError('Incomplete lichen pillar payload')
    for name,digest in payload['files'].items():
        path = source/name
        # Base can verify an LFS object ID. The editor needs the actual image.
        if allow_texture_pointers and path.suffix=='.png':
            actual = content_digest(path)
        else:
            actual = hashlib.sha256(path.read_bytes()).hexdigest()
        if actual!=digest:
            raise ValueError('Lichen pillar source mismatch: '+name)
    for name,spec in payload['assets'].items():
        counts,sizes = spec['triangles'],spec['screen_sizes']
        if (len(sizes)!=4 or len(counts)!=4 or sizes[0]!=1
                or not all(a>b>0 for a,b in zip(sizes,sizes[1:]))
                or not all(a>b>0 for a,b in zip(counts,counts[1:]))):
            raise ValueError('Invalid lichen pillar LODs: '+name)
    return payload


def mesh_path(asset):
    name = 'SM_Lichen'+asset.title()
    return f'{ASSET_ROOT}/{name}.{name}'


def build_specs(source=SOURCE):
    payload = validate_source(source,allow_texture_pointers=True)
    digest = hashlib.sha256((source/'payload.json').read_bytes()).digest()
    def project(slug):
        return catalog.AssetKey(catalog.Namespace.MATTEKAR,catalog.AssetKind.SETUP,
                                catalog.AssetIdentity.project_slug(slug))
    records,bundles = [],[]
    for identity,asset in payload['routes'].items():
        record = catalog.RecordSpec(payload_key=project('lichen-pillar-'+asset),
            target_key=catalog.AssetKey(catalog.Namespace.AC_PORTAL,catalog.AssetKind.SETUP,
                                       catalog.AssetIdentity.did32(int(identity,16))),
            family=catalog.PresentationFamily.WORLD_ART,rendition=catalog.Rendition.REMASTERED,
            expected_class='/Script/Engine.StaticMesh',paths=(mesh_path(asset),),
            bundle_key=project('lichen-pillar-for-'+identity.lower()),
            source_hash=digest,authoring_hash=digest,recipe_id=RECIPE,recipe_revision=1,
            provenance=catalog.ProvenanceKind.PROJECT_AUTHORED,license_id='MIT',
            relation=catalog.ProvidesRelation.EQUIVALENT_PAYLOAD,
            provides_contract='WorldArtSetupMeshV1',provides_contract_revision=1)
        records.append(record)
        bundles.append(catalog.BundleSpec(key=record.bundle_key,rendition=record.rendition,
            family_mask=1<<int(record.family),members=(catalog.BundleMemberSpec(record.core_id()),),
            recipe_id=RECIPE,recipe_revision=1))
    return tuple(records),tuple(bundles)
