-- Smart Waste Bin: core schema.
-- Device ids are text ("BIN-001") so they match the firmware and the SMS text.

create type public.app_role as enum ('admin', 'student');
create type public.card_status as enum ('active', 'lost', 'unassigned');
create type public.ledger_reason as enum ('EARNED', 'REDEEMED', 'ADJUST');
create type public.lock_action as enum ('UNLOCK', 'DENIED');

-- ---------------------------------------------------------------------------
create table public.app_settings (
  id boolean primary key default true check (id),     -- single row
  items_per_point int not null default 5 check (items_per_point between 1 and 100),
  peso_per_point numeric(8, 2) not null default 1.00
);
insert into public.app_settings default values;

create table public.profiles (
  id uuid primary key references auth.users (id) on delete cascade,
  role public.app_role not null default 'student',
  full_name text not null check (length(full_name) between 1 and 120),
  student_no text unique check (student_no ~ '^[A-Za-z0-9-]{3,20}$'),
  course_year text,
  section text,
  created_at timestamptz not null default now(),
  check (role = 'admin' or student_no is not null)
);
create index profiles_course_section_idx on public.profiles (course_year, section);

create table public.rfid_cards (
  uid text primary key check (uid ~ '^[0-9A-F]{4,20}$'),
  user_id uuid references public.profiles (id) on delete set null,
  status public.card_status not null default 'unassigned',
  registered_at timestamptz not null default now(),
  check (status <> 'active' or user_id is not null),
  check (status <> 'unassigned' or user_id is null)
);
create index rfid_cards_user_idx on public.rfid_cards (user_id);

create table public.devices (
  id text primary key check (id ~ '^[A-Za-z0-9_-]{1,32}$'),
  name text not null,
  location text,
  api_key_hash text not null check (api_key_hash ~ '^[0-9a-f]{64}$'),
  last_seen timestamptz,
  fw_version text,
  model_version text,
  config jsonb not null default '{}'::jsonb,
  config_version int not null default 1,
  cards_version int not null default 1,
  enroll_mode_until timestamptz,
  created_at timestamptz not null default now()
);

create table public.device_status (
  id bigint generated always as identity primary key,
  device_id text not null references public.devices (id) on delete cascade,
  ts timestamptz not null default now(),
  fill_plastic smallint check (fill_plastic between 0 and 100),
  fill_paper smallint check (fill_paper between 0 and 100),
  fill_metal smallint check (fill_metal between 0 and 100),
  fill_unknown smallint check (fill_unknown between 0 and 100),
  batt_v real,
  load_ma real,
  solar_ma real,
  rssi smallint,
  backlog int
);
create index device_status_device_ts_idx on public.device_status (device_id, ts desc);

create table public.disposal_events (
  id bigint generated always as identity primary key,
  device_id text not null references public.devices (id) on delete cascade,
  seq bigint not null check (seq > 0),
  device_ts timestamptz,                -- null when the bin had no clock yet
  received_at timestamptz not null default now(),
  uid text,                             -- card UID, null if no card
  user_id uuid references public.profiles (id) on delete set null,
  fomo_class text not null,
  confidence real not null check (confidence between 0 and 1),
  objects smallint not null check (objects >= 0),
  inductive boolean not null,
  final_class text not null check (final_class in ('plastic', 'paper', 'metal', 'unknown')),
  compartment smallint not null check (compartment between 0 and 4),  -- 0 = not sorted
  unique (device_id, seq)
);
create index disposal_events_user_idx on public.disposal_events (user_id, received_at desc);
create index disposal_events_received_idx on public.disposal_events (received_at desc);
create index disposal_events_uid_idx on public.disposal_events (uid) where user_id is null;

create table public.points_ledger (
  id bigint generated always as identity primary key,
  user_id uuid not null references public.profiles (id) on delete cascade,
  delta int not null check (delta <> 0),
  reason public.ledger_reason not null,
  ref_event_id bigint references public.disposal_events (id) on delete set null,
  by_admin uuid references public.profiles (id) on delete set null,
  note text,
  created_at timestamptz not null default now(),
  check (reason <> 'EARNED' or delta = 1),
  check (reason = 'EARNED' or by_admin is not null),
  check (reason <> 'REDEEMED' or delta < 0)
);
create index points_ledger_user_idx on public.points_ledger (user_id, created_at desc);
-- An event can complete at most one point: makes award_points() idempotent.
create unique index points_ledger_earned_event_uq on public.points_ledger (ref_event_id) where reason = 'EARNED';

create table public.lock_events (
  id bigint generated always as identity primary key,
  device_id text not null references public.devices (id) on delete cascade,
  seq bigint not null check (seq > 0),
  admin_user_id uuid references public.profiles (id) on delete set null,
  card_uid text,
  action public.lock_action not null,
  ts timestamptz,
  received_at timestamptz not null default now(),
  unique (device_id, seq)
);
create index lock_events_received_idx on public.lock_events (received_at desc);

create table public.card_taps (
  id bigint generated always as identity primary key,
  device_id text not null references public.devices (id) on delete cascade,
  seq bigint not null check (seq > 0),
  uid text not null,
  ts timestamptz,
  received_at timestamptz not null default now(),
  unique (device_id, seq)
);
create index card_taps_received_idx on public.card_taps (received_at desc);

create table public.alerts (
  id bigint generated always as identity primary key,
  device_id text not null references public.devices (id) on delete cascade,
  type text not null check (type in ('BIN_FULL', 'LOW_BATT', 'FAULT')),
  detail text not null default '',
  created_at timestamptz not null default now(),
  resolved_at timestamptz,
  resolved_by uuid references public.profiles (id) on delete set null
);
create index alerts_open_idx on public.alerts (device_id, type) where resolved_at is null;
create index alerts_created_idx on public.alerts (created_at desc);
