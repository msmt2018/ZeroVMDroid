<script setup lang="ts">
import type { DeepReadonly } from 'vue'
import { useI18n } from 'vue-i18n'
import type { components } from '../../generated/api'
type Finding = components['schemas']['HostAccessFinding']
// Options that reach the host from the root VM process, as droidvmd reports them.
defineProps<{ findings: DeepReadonly<Finding[]>; total: number }>()
const { t } = useI18n()
const kindKeys = {
  shared_dir: 'hostAccessSharedDir',
  environment_variable: 'hostAccessEnvironment',
  extra_option: 'hostAccessExtraOption',
  serial_port: 'hostAccessSerialPort',
  boot_file: 'hostAccessBootFile',
} as const
</script>
<template>
  <ul class="host-access">
    <li v-for="(finding, index) in findings" :key="index">
      <strong>{{ t(kindKeys[finding.kind]) }}</strong>
      <code>{{ finding.option }}</code>
      <span v-if="finding.value">{{ finding.value }}</span>
      <span v-if="finding.rootAccess" class="root">{{ t('hostAccessRoot') }}</span>
    </li>
    <li v-if="total > findings.length">
      {{ t('hostAccessMore', { count: total - findings.length }) }}
    </li>
  </ul>
</template>
<style scoped>
.host-access {
  display: grid;
  gap: var(--space-2);
  padding-inline-start: var(--space-4);
  margin: 0;
  overflow-wrap: anywhere;
}
li > * + * {
  margin-inline-start: var(--space-2);
}
code {
  font-family: var(--font-mono, monospace);
}
.root {
  color: var(--md-sys-color-error);
  font-weight: 600;
}
</style>
