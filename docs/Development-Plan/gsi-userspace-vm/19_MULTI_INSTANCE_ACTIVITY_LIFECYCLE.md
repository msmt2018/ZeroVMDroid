# Multi-Instance Activity and Guest Lifecycle

## Objective

Allow multiple independent Guest Android instances to be opened in distinct Host Activity/task instances, switched through Android Recents or the app UI, and restored without restarting a running Guest merely because its Activity or Surface was destroyed.

## Instance identity and isolation

Every VM uses a stable VmInstanceId. The ID maps to one Guest Runtime, process/memory state, writable storage, property area, Binder context, virtual devices, GraphicsSession, GuestDisplaySession and input route. Never use a process-global currentVm or global current Surface.

VM A, B and C must not share writable userdata/overlay, Binder state, buffer/fence registries, input queues or mutable runtime state. A shared physical GPU is coordinated by a host resource scheduler; logical contexts and session resources remain isolated.

## Activity/task model

VirtualMachineActivity uses standard launch semantics so multiple instances can exist. Task affinity and NEW_DOCUMENT/MULTIPLE_TASK may be used where tested to create independent tasks. Avoid singleTask/singleInstance for this model. Every launch carries an explicit VmInstanceId and resolves it through VmInstanceRegistry. Activity does not construct Guest Engine or Binder daemon.

Activity is a presentation/controller endpoint, not the owner of Guest Runtime. Surface, SurfaceView and EGL window-surface objects are transient and must not be persisted in a database or retained as durable ViewModel state.

## Lifecycle state separation

Guest Runtime, Guest Android, GraphicsSession, GuestDisplaySession, Surface binding and Activity each have separate states. For example, Activity STOPPED may coexist with Guest Runtime RUNNING and display target DETACHED. A user-requested VM pause is an explicit runtime command, not a side effect of onStop.

- onCreate: resolve stable instance ID and observe state.
- Surface available: attach to existing display session.
- Surface size/rotation change: update display metrics and input transform.
- Surface destroyed: detach and release only the old surface binding.
- onStop: apply background presentation/resource policy; do not implicitly terminate Guest.
- Activity recreation: rebind to same session generation.
- VM close: stop Guest and release runtime/session/storage references according to explicit policy.

## Background execution

Background Guest execution is subject to Android version, foreground-service type/permission, notification, process importance, thermal and memory policies. A foreground service can improve conditions but cannot guarantee indefinite survival. The app must expose truthful runtime status and avoid claims that Activity tasks keep the process alive.

When backgrounded, frame presentation may be paused or throttled while Guest state continues. Retain the last frame or re-render after reattachment. The policy is per instance and subject to global CPU/GPU/memory budgets.

## Recovery

Persist instance identity, imported image identity, storage references and restart metadata. Do not persist raw Surface/EGL handles as durable state. On host process death, restore only what can be safely reconstructed; if Guest execution state was not checkpointed, report that Guest must reboot rather than claim seamless continuation.

## Logical source map

app/instance: VmInstanceId, descriptor, registry, repository, lifecycle and runtime binding.
app/activity: VirtualMachineActivity, launcher, task manager, Activity registry and result handling.
app/display: GuestDisplayController, session, state, metrics/config and surface binding.
app/service: foreground runtime service, notification, connection and background policy.
app/ui/vm_display: Compose screen, display container, toolbar, controls, switch panel and error state.
app/viewmodel: display and instance-list state models.

## Milestones

P139 instance registry; P140 multi-VM runtime manager; P141 Activity launcher; P142 task management; P143 Activity-to-instance registry; P144 GraphicsSession manager; P145 buffer isolation; P146 context management; P147 Surface attach/detach; P148 background display policy; P149 background runtime policy; P150 Activity recreation recovery; P151 switching; P152 resource scheduler; P153 process-death recovery; P154 input isolation; P155 storage isolation; P156 stress tests.

## Acceptance tests

Create 2, 3 and 5 Activities/instances where device capacity permits; switch A→B→C→A; destroy/recreate Activity A; detach/reattach surfaces; close A while B/C continue; pause B without affecting A/C; verify per-instance input/storage/graphics isolation; apply resource pressure and ensure deterministic degradation or refusal. Record actual device capacity rather than hard-coding a maximum instance count.
