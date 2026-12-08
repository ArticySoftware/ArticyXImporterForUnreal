## Unreal Importer next Changelog :

- New Features:
    - Text extension parity with the Unity importer
    - Text extension settings "Resolve strings" and "Allow invalid tokens"
    - Project hierarchy imported into the database, with `UArticyHierarchyManager` for navigating it
    - Tree view in the Articy object picker, similar to articy's navigator
    - Runtime type system with feature and inherited property metadata
    - Database object filtering by ID, technical name, display name or text
    - Generated getters for non-localizable text properties
    - Cloning with a consecutive instance ID
    - Removing a single clone or all clones of an object
    - Type-based object notifications
    - Object notifications for properties set by scripts
    - Object notifications in Blueprint
    - Removing all object notification listeners
    - Flow player pauses on connections
    - Continuous branch recalculation on the flow player
    - Manual triggering of the flow player callbacks
    - Flow player setup validation
    - Getting the current object of the flow player
    - Class icons for the flow player and the flow debugger
    - `HasMenuText` to check for empty menu text
    - Database view with object list, filter and property inspector
    - Import help box with import button in the database view
    - Plugin update label for GitHub and Fab installs
    - Extra localization settings
    - Import progress with stages in the import window
    - Text and VO asset lookup by culture
    - Fallback culture for missing texts and VO assets
    - Setting to leave missing translations out of the string tables
- Changes:
    - Invalid text extension tokens resolve to an empty string instead of their source name
    - Flow player details panel hides fields that only apply while playing
    - `EArticyPausableType` no longer carries flag operators; use `ArticyPauseOnFlag`
    - Object notification listeners are kept by the notification manager
    - Object notification filter matches properties, as in the Unity importer
    - `UArticyObjectNotificationManager::Get` takes a world context
    - Missing translations are filled from the fallback culture or the primary language
- Fixes:
    - Fix type metadata not available at runtime
    - Fix packaging for projects upgraded from the Articy Importer plugin name
    - Fix output pin script executed twice by FinishCurrentPausedObject
    - Fix flow player crash on a garbage-collected expresso instance
    - Fix global variables reset by garbage collection during play
    - Fix type metadata not available at runtime
    - Fix packaging for projects upgraded from the Articy Importer plugin name
    - Fix localizable and non-localizable text properties being imported with the same type
    - Fix ShadowedOperation not linking outside the runtime module
    - Fix SetPauseOn only ever setting the first pausable type
    - Fix editor crash when clicking "Show selected object in articy:draft"
    - Fix nested tags not being bundled by the rich text conversion
    
## Unreal Importer v1.6.1 Changelog :

- Fixes:
  - Fix initial import doesn't trigger code generation
  - Fix editor crashes on stop PIE due to standalone-rooted runtime GV clone
  - Fix cook failure due to outdated Blueprint references
- Changes:
    - `GetMenuText` returns `...` for empty menu text

## Unreal Importer 1.6.0 Changelog :

- New Features:
    - Selective package import
    - Multi-file merge for layered selective import
    - Per-package default-load flag driven from the manifest
- Changes:
    - Package assets keyed by ID for rename resilience
    - Audio import rewrite for improved handling
    - More resilient localization loading
    - Object deduplication across packages
    - Sort flow branches by target position
    - Per-asset package eviction
    - Editor-restart reminder on importer upgrade
- Fixes:
    - Fix occasional CTD in object asset picker
    - Fix stale import data on reimport
    - Defensive UI rendering for unresolved references
    - Fix default package handling
    - Fix include order and missing includes
    - Handle CSV import dialog
    - Fix crash regenerating assets after hot reload
- Known Issues:
    - Possible crash on Play after upgrading
    
## Unreal Importer 1.5.0 Changelog :

- New Features:
    - Unreal Engine 5.7 support
- Changes:
    - Improved safety of cached setting handling
- Fixes:
    - Fix issues with build automation
    - Fix import bugs
    - Style fixes in comments
    
## Unreal Importer 1.4.2 Changelog :

- Fixes:
    - Bug fixes on import and build automation

## Unreal Importer 1.4.1 Changelog :

- Fixes:
    - Adjust binding for menu on Unreal Engine 5.6

## Unreal Importer 1.4.0 Changelog :

- New Features:
    - Unreal Engine 5.6 support

## Unreal Importer 1.3.3 Changelog :

- New Features:
    - Database lifecycle management

## Unreal Importer 1.3.2 Changelog :

- Fixes:
    - Fix issues with nested rich text
    - Improve stability of rich text imports
    - Code cleanup for rich text imports

## Unreal Importer 1.3.1 Changelog :

 - Changes:
    - Numerous code optimizations

## Unreal Importer 1.3.0 Changelog :

- New Features:
    - Compatibility with Unreal Engine 5.5
    - Audio assets handling outside of Audio folder
    - Rich text handling supports more entities
- Changes:
    - Improved compatibility with Unreal Engine 5.4
    - Improved Perforce compatibility
    - Updated .NET collection handling in build
    - Handle reloading packaging settings on import
    - Code style improvements
- Fixes:
    - Fix import crash on project upgrade
    - Fix issue with voice-over access calls
    - Fix compilation bugs with some build settings
    - Fix type base struct macro
    - Several general code fixes 

## Unreal Importer 1.2.1 Changelog :

- Changes:
	- Handle language variations in localization
	- Move Expresso script loading code into runtime
- Fixes:
	- Fix issue with shadow states on multiple flow players
	- Fix rich text tag processing
	- Fix escaping on source localization strings

## Unreal Importer 1.2.0 Changelog :

- New Features:
	- Compatibility with latest articy:draft X version
	- Support seen, unseen and fallback functionality
	- Feature property text localization
	- Return arbitrary localized properties in Blueprint
	- Improved compatibility with Unreal Engine 5.4
- Fixes:
	- Fix backup text display issue
	- Address Unreal warnings
	- Handle Unreal deprecations
	- Fix missing Blueprint category

## Unreal Importer 1.1.1 Changelog :

- Changes:
	- Split definitions and declarations for ExpressoType structs 
- Fixes:
	- Handle cast issues in Unreal Engine 5.4
	- Fix string field loading in import

## Unreal Importer 1.1.0 Changelog : 

- New Features
	- Support for Unreal Engine 5.4

## Unreal Importer 1.0.3 Changelog : 

- Changes:
	- Restructure string table generation to be macro compatible
	- Add ability to verify/update string table inclusion

## Unreal Importer 1.0.2 Changelog : 

- Fixes:
	- Minor compatibility issues
	- Avoid deprecated functionality

## Unreal Importer 1.0.1 Changelog : 

- New Features
	- Maintain data clones across world partitions
	- Allow escaping of rich text markup
	- Importing of voice over assets
	- Localisation of display names
- Changes:
	- Clean up removed classes from generated code
	- Abtract localisation out of interfaces
	- Log clones as normal events in runtime category
- Fixes:
	- Fixed crash on invalid rich text markup
	- Fixed hot reload crashing issue
	- Fixed incorrect localisation mappings in Slate UI
	- Fixed issues with some text extension variables

## Unreal Importer 1.0.0 Changelog :

- Support for articy:draft X
