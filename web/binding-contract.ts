import type { ComponentType, ReactNode } from 'react';

export interface BrowserBindingProps {
  readonly attributes: Readonly<Record<string, string>>;
  readonly children: ReactNode;
  emit(event: string, value: string): void;
}

export type BrowserBindings = Readonly<Record<string, {
  component: ComponentType<BrowserBindingProps>;
  events: ReadonlyArray<string>;
}>>;
