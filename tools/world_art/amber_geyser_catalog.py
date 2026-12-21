"""Mineral cone bindings. A Setup retains its own default particle script."""
import hashlib
import json
from pathlib import Path

from tools.rendition import catalog_v1 as catalog

SOURCE = Path(__file__).resolve().parents[2] / 'ue/SourceArt/Mattekar/Rendition/WorldArt/MineralGeysers'
ASSET = 'amber-mineral-geyser'
ROOT = '/Game/Mattekar/Rendition/WorldArt/MineralGeysers'
MESH = f'{ROOT}/SM_AmberGeyser.SM_AmberGeyser'
GREEN_MESH = f'{ROOT}/SM_GreenGeyser.SM_GreenGeyser'
ROUTES = {0x02000584: MESH, 0x02000585: GREEN_MESH, 0x02000586: MESH}


def validated_digest():
    record = json.loads((SOURCE / 'provenance.json').read_bytes())
    files = {name: hashlib.sha256((SOURCE / name).read_text(encoding='ascii').encode('ascii')).hexdigest()
             for name in ('acid_vent.py', 'geyser_materials.py')}
    if (record['asset'] != ASSET or record['target_setups'] != [f'0x{key:08X}' for key in ROUTES]
            or record['status'] != 'accepted' or record['provenance'] != 'ProjectAuthored'
            or record['spdx_license'] != 'MIT' or record['files'] != files):
        raise ValueError('Amber geyser source differs from its accepted payload')
    return hashlib.sha256(b"".join(bytes.fromhex(value) for value in files.values())).digest()


def build_specs():
    digest = validated_digest()
    def project(name):
        return catalog.AssetKey(catalog.Namespace.MATTEKAR, catalog.AssetKind.SETUP,
                                catalog.AssetIdentity.project_slug(name))
    records = []
    bundles = []
    for setup, mesh in ROUTES.items():
        payload = 'green-mineral-geyser' if mesh == GREEN_MESH else ASSET
        bundle = ASSET if setup == 0x02000586 else f'mineral-geyser-{setup:08x}'
        record = catalog.RecordSpec(
            payload_key=project(payload + '-payload'),
            target_key=catalog.AssetKey(catalog.Namespace.AC_PORTAL, catalog.AssetKind.SETUP,
                                        catalog.AssetIdentity.did32(setup)),
            family=catalog.PresentationFamily.WORLD_ART, rendition=catalog.Rendition.REMASTERED,
            expected_class='/Script/Engine.StaticMesh', paths=(mesh,), bundle_key=project(bundle),
            source_hash=digest, authoring_hash=digest, recipe_id=ASSET, recipe_revision=2,
            provenance=catalog.ProvenanceKind.PROJECT_AUTHORED, license_id='MIT',
            relation=catalog.ProvidesRelation.EQUIVALENT_PAYLOAD,
            provides_contract='WorldArtSetupMeshV1', provides_contract_revision=1)
        records.append(record)
        bundles.append(catalog.BundleSpec(
            key=record.bundle_key, rendition=record.rendition, family_mask=1 << int(record.family),
            members=(catalog.BundleMemberSpec(record.core_id()),),
            recipe_id=record.recipe_id, recipe_revision=record.recipe_revision))
    return tuple(records), tuple(bundles)
