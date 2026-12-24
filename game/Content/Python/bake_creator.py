"""The level of the character creator, L_CharacterCreator.

Called by bake_character.py. It starts from the studio of the test level, so the character has to be
baked and that level made first. The character stands in the level, so its assets are cooked with it.
"""

import json
from pathlib import Path

import unreal

STUDIO = '/Game/Hoamat/Characters/Test/L_CharacterTest'
# in the Generated folder: made anew by every bake, not kept in git
LEVEL = '/Game/Hoamat/Characters/Test/Generated/L_CharacterCreator'


def make_level():
    settings = json.loads((Path(__file__).parent / 'character.json').read_text())
    assets = unreal.EditorAssetLibrary
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    # leave the level that is about to be replaced
    levels.load_level(STUDIO)
    if assets.does_asset_exist(LEVEL):
        assets.delete_asset(LEVEL)
    if not levels.new_level_from_template(LEVEL, STUDIO):
        raise RuntimeError(f'cannot make {LEVEL}')

    character = actors.spawn_actor_from_class(unreal.HoamatCharacter, unreal.Vector(), unreal.Rotator())
    character.set_editor_property('people', [unreal.load_asset(f"{settings['folder']}/{person['name']}/DA_Person")
                                             for person in settings['people']])
    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    mode = unreal.load_class(None, '/Script/HoamatCharacter.HoamatCreatorMode')
    world.get_world_settings().set_editor_property('default_game_mode', mode)
    levels.save_current_level()
