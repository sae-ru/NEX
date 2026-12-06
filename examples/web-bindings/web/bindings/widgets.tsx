import { useEffect, useRef, useState } from 'react';
import { Chart } from 'chart.js/auto';
import { Root, Thumb } from '@radix-ui/react-switch';
import type { BrowserBindingProps } from '../binding-contract.ts';

export function EventChart({attributes}: BrowserBindingProps) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const [last, setLast] = useState("");
  useEffect(() => {
    const element = canvas.current;
    if (!element) return;
    const chart = new Chart(element, {
      type: 'bar',
      data: {
        labels: ['Recent events'],
        datasets: [{label: attributes.label, data: [0], backgroundColor: '#147d73'}],
      },
      options: {responsive: false, animation: false},
    });
    const events = new EventSource(attributes.live);
    let count = 0;
    events.onmessage = event => {
      const message: {data: string} = JSON.parse(event.data);
      setLast(message.data);
      chart.data.datasets[0].data = [++count];
      chart.update();
    };
    return () => {
      events.close();
      chart.destroy();
    };
  }, [attributes.label, attributes.live]);
  return <section>
    <canvas ref={canvas} width={420} height={210} aria-label={attributes.label} role="img" />
    <output aria-label="Last event">{last}</output>
  </section>;
}

export function ChartSwitch({attributes, children, emit}: BrowserBindingProps) {
  return <label>
    <Root aria-label="Show chart" checked={attributes.value === 'true'}
      onCheckedChange={checked => emit('change', String(checked))}>
      <Thumb />
    </Root>
    {children}
  </label>;
}
