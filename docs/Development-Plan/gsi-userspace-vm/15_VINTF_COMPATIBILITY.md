# VINTF Manifest and Compatibility Matrix

## Purpose
Define structural parsing and compatibility evaluation between Guest framework declarations and ZeroDroid virtual HAL services.

## Inputs
Device and framework manifests; device and framework compatibility matrices; VINTF fragments from supported APEX packages; kernel/runtime capability facts; and Guest Android release profile.

## Parsing
Use hardened XML parsing with DTD and external entity resolution disabled. Preserve schema/version, manifest type, HAL name, format, transport, optionality, interface, instance, version, architecture and kernel requirements. Validate duplicate/conflicting declarations and schema support. Model typed package/interface/instance/version/transport records rather than flattening declarations.

## Compatibility evaluation
Compare required framework HALs with provided Guest virtual HALs and required device HALs with framework matrices. Evaluate optionality, version ranges, AIDL/HIDL transport, instance names, architecture, kernel constraints, service registration and Binder readiness. Structural VINTF match does not prove behavioral compatibility.

## Host/Guest boundary
Guest VINTF describes virtual devices/services inside Guest; it must not blindly copy the physical host manifest. Host hardware may be projected only through explicit secure adapters. No host root or unrestricted device-node access is implied. Unsatisfied kernel requirements are blockers.

## Result states
COMPATIBLE_STRUCTURALLY, COMPATIBLE_WITH_GAPS, INCOMPATIBLE, UNKNOWN and BEHAVIOR_UNVERIFIED.

## Tests and output
Use official schemas and versioned fixtures. Test malformed XML, duplicates, version ranges, AIDL/HIDL mismatch, missing instances, kernel constraints, optional declarations and APEX fragments. Differentially compare with AOSP libvintf. Emit each requirement, source, matched provider, evidence level, blocker and remediation. XML parsing alone never establishes full compatibility.
