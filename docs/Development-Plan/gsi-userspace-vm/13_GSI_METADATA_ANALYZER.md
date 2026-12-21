# GSI Metadata Analyzer

## Purpose
Convert read-only image observations into a versioned Guest profile and compatibility report. Unknown values remain unknown.

## Inputs
Artifact provenance; ext4/EROFS filesystem metadata; build properties; ELF/ABI metadata; VINTF manifests and matrices; APEX manifests; init RC files; and partition metadata when present.

## Build properties
Parse property files with Android-compatible escaping and line rules. Record product/build identifiers, SDK, release, security patch, fingerprint, ABI lists, VNDK/target-level properties and Treble indicators. Preserve source path and line provenance. Report conflicting duplicate keys.

## ABI and ELF
Inspect ELF class, machine, endianness, interpreter, program headers, dynamic tags and required libraries. Record arm64-v8a facts without assuming all binaries are 64-bit. Mark unsupported runtime requirements explicitly.

## VINTF
Collect device/framework manifests and compatibility matrices, including relevant APEX fragments. Preserve HAL name, format, transport, instance, interface, version and kernel requirements. See 15_VINTF_COMPATIBILITY.md.

## APEX
Read apex_manifest.json and associated metadata where supported. Record package, version, provides/requires, key/certificate metadata when available, compression and activation requirements. Do not assume import-time analysis proves runtime activation.

## Init
Index init*.rc and imported RC files. Extract service, class, user/group, capabilities, namespace, seclabel, sockets, triggers and imports with source provenance. See 14_ANDROID_INIT_LANGUAGE.md.

## Profile and decisions
A versioned GsiProfile contains artifact identity/hash, release/SDK/fingerprint, ABI, filesystem/partition facts, VINTF requirements, APEX inventory, init graph, required compatibility features, unknowns and analyzer/schema versions. Separate parseable, structurally importable, runtime-candidate and qualified outcomes. SDK alone never establishes support.

## Tests
Use fixtures across Android releases. Test malformed properties, duplicate keys, ELF edge cases, invalid XML, fragmented VINTF, malformed APEX metadata and RC imports. Maintain deterministic golden reports for pinned samples.
