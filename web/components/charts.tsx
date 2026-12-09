"use client";

import { Bar, BarChart, CartesianGrid, Legend, Line, LineChart, ResponsiveContainer, Tooltip, XAxis, YAxis } from "recharts";

const COLORS = { plastic: "#2563eb", paper: "#16a34a", metal: "#ca8a04", unknown: "#dc2626" };

export function ClassBars({ data }: { data: { key: string; plastic: number; paper: number; metal: number; unknown: number }[] }) {
  return (
    <div className="h-72 w-full">
      <ResponsiveContainer>
        <BarChart data={data}>
          <CartesianGrid strokeDasharray="3 3" vertical={false} />
          <XAxis dataKey="key" fontSize={12} />
          <YAxis allowDecimals={false} fontSize={12} />
          <Tooltip />
          <Legend />
          {(Object.keys(COLORS) as (keyof typeof COLORS)[]).map((k) => (
            <Bar key={k} dataKey={k} stackId="a" fill={COLORS[k]} />
          ))}
        </BarChart>
      </ResponsiveContainer>
    </div>
  );
}

export function PowerLines({ data }: { data: { t: string; batt_v: number | null; solar_w: number | null; load_w: number | null }[] }) {
  return (
    <div className="h-72 w-full">
      <ResponsiveContainer>
        <LineChart data={data}>
          <CartesianGrid strokeDasharray="3 3" vertical={false} />
          <XAxis dataKey="t" fontSize={11} minTickGap={40} />
          <YAxis yAxisId="v" domain={["auto", "auto"]} fontSize={12} unit=" V" />
          <YAxis yAxisId="w" orientation="right" fontSize={12} unit=" W" />
          <Tooltip />
          <Legend />
          <Line yAxisId="v" dataKey="batt_v" name="battery V" stroke="#0f766e" dot={false} />
          <Line yAxisId="w" dataKey="solar_w" name="solar W" stroke="#ca8a04" dot={false} />
          <Line yAxisId="w" dataKey="load_w" name="load W" stroke="#dc2626" dot={false} />
        </LineChart>
      </ResponsiveContainer>
    </div>
  );
}
