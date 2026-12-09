-- Points, relinking, versions, offline status and the device RPCs used by the
-- Next.js API (service role only).

-- ---------------------------------------------------------------------------
-- Helpers
create or replace function public.is_admin()
returns boolean
language sql stable security definer set search_path = public
as $$
  select exists (select 1 from public.profiles where id = auth.uid() and role = 'admin');
$$;

create or replace function public.default_device_config()
returns jsonb
language sql immutable
as $$
  select jsonb_build_object(
    'min_conf', 0.70, 'metal_min_conf', 0.60,
    'servo_angles', jsonb_build_array(0, 60, 120, 180), 'servo_home', 0,
    'flap_level', 90, 'flap_tilt', 70,
    'empty_depths', jsonb_build_array(40, 40, 40, 40),
    'full_pct', 85, 'clear_pct', 20,
    'low_batt_v', 12.3, 'crit_batt_v', 11.8,
    'session_s', 60, 'unlock_ms', 5000, 'backlight_s', 30,
    'items_per_point', 5,
    'fomo_threshold', 0.5, 'collect_mode', false,
    'apn', 'internet', 'admin_sms', jsonb_build_array()
  );
$$;

-- Items that count: plastic or metal that were actually sorted, by a linked student.
create or replace function public.counts_for_points(p_final text, p_compartment smallint)
returns boolean
language sql immutable
as $$ select p_final in ('plastic', 'metal') and p_compartment between 1 and 4; $$;

-- ---------------------------------------------------------------------------
-- Points: floor(counted / items_per_point) EARNED rows per student, each
-- pointing at the event that completed that point. Idempotent: running it
-- again (duplicate upload, relink, concurrent trigger) never double-awards.
create or replace function public.award_points(p_user uuid)
returns int
language plpgsql security definer set search_path = public
as $$
declare
  v_per int;
  v_counted int;
  v_have int;
  v_added int;
begin
  if p_user is null then return 0; end if;
  -- serialise per student: concurrent batches cannot both see "one point missing"
  perform pg_advisory_xact_lock(hashtext('award_points:' || p_user::text));
  select items_per_point into v_per from app_settings;
  select count(*) into v_counted from disposal_events e
   where e.user_id = p_user and counts_for_points(e.final_class, e.compartment);
  select count(*) into v_have from points_ledger
   where user_id = p_user and reason = 'EARNED';
  if v_counted / v_per <= v_have then return 0; end if;

  with counted as (
    select e.id, row_number() over (order by e.received_at, e.id) as n
    from disposal_events e
    where e.user_id = p_user and counts_for_points(e.final_class, e.compartment)
  ), ins as (
    insert into points_ledger (user_id, delta, reason, ref_event_id, note)
    select p_user, 1, 'EARNED', c.id, 'auto'
    from counted c
    where c.n % v_per = 0
      and not exists (select 1 from points_ledger l where l.ref_event_id = c.id and l.reason = 'EARNED')
    order by c.n
    limit (v_counted / v_per) - v_have
    on conflict do nothing
    returning 1
  )
  select count(*) into v_added from ins;
  return v_added;
end;
$$;

create or replace function public.trg_disposal_award()
returns trigger
language plpgsql security definer set search_path = public
as $$
begin
  if new.user_id is not null and counts_for_points(new.final_class, new.compartment) then
    perform award_points(new.user_id);
  end if;
  return null;
end;
$$;

create trigger disposal_events_award
after insert on public.disposal_events
for each row execute function public.trg_disposal_award();

create or replace view public.student_balances
with (security_invoker = true)
as
select
  p.id as user_id,
  p.full_name,
  p.student_no,
  p.course_year,
  p.section,
  coalesce((select sum(l.delta) from public.points_ledger l where l.user_id = p.id), 0)::int as balance,
  coalesce((select count(*) from public.points_ledger l where l.user_id = p.id and l.reason = 'EARNED'), 0)::int as earned,
  (select count(*) from public.disposal_events e
     where e.user_id = p.id and public.counts_for_points(e.final_class, e.compartment))::int as counted_items,
  ((select count(*) from public.disposal_events e
     where e.user_id = p.id and public.counts_for_points(e.final_class, e.compartment))
   % (select items_per_point from public.app_settings))::int as progress,
  (select items_per_point from public.app_settings) as items_per_point
from public.profiles p
where p.role = 'student';

-- ---------------------------------------------------------------------------
-- Cards: assign (with relink backfill), mark lost.
create or replace function public.assign_card(p_uid text, p_user uuid)
returns int  -- points awarded by the backfill
language plpgsql security definer set search_path = public
as $$
declare
  v_uid text := upper(regexp_replace(p_uid, '[^0-9A-Fa-f]', '', 'g'));
  v_status card_status;
begin
  if auth.uid() is not null and not is_admin() then
    raise exception 'admin only' using errcode = '42501';
  end if;
  if not exists (select 1 from profiles where id = p_user) then
    raise exception 'unknown user %', p_user;
  end if;
  select status into v_status from rfid_cards where uid = v_uid for update;
  if v_status = 'active' and (select user_id from rfid_cards where uid = v_uid) <> p_user then
    raise exception 'card % is active for another user', v_uid;
  end if;
  insert into rfid_cards (uid, user_id, status)
  values (v_uid, p_user, 'active')
  on conflict (uid) do update set user_id = excluded.user_id, status = 'active';

  -- Backfill: earlier anonymous events with this card now belong to the student.
  update disposal_events set user_id = p_user where uid = v_uid and user_id is null;
  return award_points(p_user);
end;
$$;

create or replace function public.mark_card_lost(p_uid text)
returns void
language plpgsql security definer set search_path = public
as $$
begin
  if auth.uid() is not null and not is_admin() then
    raise exception 'admin only' using errcode = '42501';
  end if;
  update rfid_cards set status = 'lost' where uid = upper(p_uid);
end;
$$;

-- Admin redemption / adjustment (balance can never go negative).
create or replace function public.record_points(p_user uuid, p_delta int, p_reason ledger_reason, p_note text)
returns bigint
language plpgsql security definer set search_path = public
as $$
declare
  v_balance int;
  v_id bigint;
begin
  if not is_admin() then raise exception 'admin only' using errcode = '42501'; end if;
  if p_reason = 'EARNED' then raise exception 'EARNED points are automatic'; end if;
  if p_reason = 'ADJUST' and coalesce(trim(p_note), '') = '' then
    raise exception 'an adjustment needs a reason';
  end if;
  perform pg_advisory_xact_lock(hashtext('award_points:' || p_user::text));
  select coalesce(sum(delta), 0) into v_balance from points_ledger where user_id = p_user;
  if v_balance + p_delta < 0 then
    raise exception 'balance would be negative (balance %, change %)', v_balance, p_delta;
  end if;
  insert into points_ledger (user_id, delta, reason, by_admin, note)
  values (p_user, p_delta, p_reason, auth.uid(), p_note)
  returning id into v_id;
  return v_id;
end;
$$;

-- ---------------------------------------------------------------------------
-- Versions the bin polls through /api/ingest/status.
create or replace function public.trg_bump_cards_version()
returns trigger
language plpgsql security definer set search_path = public
as $$
begin
  if tg_table_name = 'rfid_cards' then
    if (tg_op = 'INSERT' and new.status <> 'active')
       or (tg_op = 'DELETE' and old.status <> 'active')
       or (tg_op = 'UPDATE' and old.status <> 'active' and new.status <> 'active') then
      return null;
    end if;
  elsif tg_table_name = 'profiles' then
    if tg_op = 'UPDATE' and old.full_name is not distinct from new.full_name
       and old.student_no is not distinct from new.student_no and old.role = new.role then
      return null;
    end if;
  end if;
  update devices set cards_version = cards_version + 1;
  return null;
end;
$$;

create trigger rfid_cards_bump after insert or update or delete on public.rfid_cards
for each row execute function public.trg_bump_cards_version();
create trigger profiles_bump after update on public.profiles
for each row execute function public.trg_bump_cards_version();

create or replace function public.trg_bump_config_version()
returns trigger
language plpgsql
as $$
begin
  if new.config is distinct from old.config then
    new.config_version := old.config_version + 1;
  end if;
  return new;
end;
$$;

create trigger devices_config_bump before update on public.devices
for each row execute function public.trg_bump_config_version();

-- ---------------------------------------------------------------------------
-- Online/offline is computed on read: offline when last_seen is older than 10 min.
create or replace view public.device_overview
with (security_invoker = true)
as
select
  d.id, d.name, d.location, d.last_seen, d.fw_version, d.model_version,
  d.config_version, d.cards_version, d.enroll_mode_until,
  (d.last_seen is not null and d.last_seen > now() - interval '10 minutes') as online,
  s.ts as status_ts, s.fill_plastic, s.fill_paper, s.fill_metal, s.fill_unknown,
  s.batt_v, s.load_ma, s.solar_ma, s.rssi, s.backlog,
  (select count(*) from public.alerts a where a.device_id = d.id and a.resolved_at is null)::int as open_alerts
from public.devices d
left join lateral (
  select * from public.device_status ds where ds.device_id = d.id order by ds.ts desc limit 1
) s on true;

-- Leaderboard by course/section: names only, no ids or student numbers.
create or replace function public.leaderboard(p_course text default null, p_section text default null, p_limit int default 20)
returns table (rank bigint, display_name text, course_year text, section text, points int)
language sql stable security definer set search_path = public
as $$
  select rank() over (order by b.earned desc),
         split_part(b.full_name, ' ', 1) || coalesce(' ' || left(nullif(split_part(b.full_name, ' ', 2), ''), 1) || '.', ''),
         b.course_year, b.section, b.earned
  from student_balances b
  where auth.uid() is not null
    and (p_course is null or b.course_year = p_course)
    and (p_section is null or b.section = p_section)
  order by b.earned desc, b.full_name
  limit least(greatest(p_limit, 1), 100);
$$;

-- ---------------------------------------------------------------------------
-- Device RPCs (called by the API with the service-role key, never by users).

-- Checks the HMAC of the device key and records last_seen.
create or replace function public.device_auth(p_device text, p_key_hash text)
returns boolean
language plpgsql security definer set search_path = public
as $$
begin
  update devices set last_seen = now() where id = p_device and api_key_hash = lower(p_key_hash);
  return found;
end;
$$;

-- acked_seq rule: highest s >= p_min such that every seq in [p_min, s] is stored.
create or replace function public.contiguous_from(p_table regclass, p_device text, p_min bigint)
returns bigint
language plpgsql stable security definer set search_path = public
as $$
declare
  v bigint;
begin
  execute format(
    'select seq from (select seq, lead(seq) over (order by seq) as nxt from %s
       where device_id = $1 and seq >= $2) x
     where nxt is null or nxt <> seq + 1 order by seq limit 1', p_table)
  into v using p_device, p_min;
  return coalesce(v, p_min - 1);
end;
$$;

create or replace function public.to_ts(p_unix bigint)
returns timestamptz
language sql immutable
as $$ select case when p_unix is null or p_unix <= 0 then null else to_timestamp(p_unix) end; $$;

create or replace function public.ingest_events(p_device text, p_events jsonb)
returns bigint
language plpgsql security definer set search_path = public
as $$
declare
  v_min bigint;
begin
  select min((e ->> 'seq')::bigint) into v_min from jsonb_array_elements(p_events) e;
  if v_min is null then return 0; end if;

  insert into disposal_events (device_id, seq, device_ts, uid, user_id, fomo_class, confidence,
                               objects, inductive, final_class, compartment)
  select p_device,
         (e ->> 'seq')::bigint,
         to_ts((e ->> 'ts')::bigint),
         nullif(nullif(upper(e ->> 'uid'), '-'), ''),
         c.user_id,
         e ->> 'fomo_class',
         least(greatest((e ->> 'conf')::real, 0), 1),
         (e ->> 'objects')::smallint,
         (e ->> 'inductive')::boolean,
         e ->> 'final_class',
         (e ->> 'compartment')::smallint
  from jsonb_array_elements(p_events) e
  left join rfid_cards c on c.uid = upper(e ->> 'uid') and c.status = 'active'
  order by (e ->> 'seq')::bigint
  on conflict (device_id, seq) do nothing;

  return contiguous_from('public.disposal_events', p_device, v_min);
end;
$$;

create or replace function public.ingest_lock(p_device text, p_events jsonb)
returns bigint
language plpgsql security definer set search_path = public
as $$
declare
  v_min bigint;
begin
  select min((e ->> 'seq')::bigint) into v_min from jsonb_array_elements(p_events) e;
  if v_min is null then return 0; end if;
  insert into lock_events (device_id, seq, admin_user_id, card_uid, action, ts)
  select p_device, (e ->> 'seq')::bigint,
         (select p.id from rfid_cards c join profiles p on p.id = c.user_id
           where c.uid = upper(e ->> 'uid') and p.role = 'admin'),
         nullif(nullif(upper(e ->> 'uid'), '-'), ''),
         (e ->> 'action')::lock_action,
         to_ts((e ->> 'ts')::bigint)
  from jsonb_array_elements(p_events) e
  on conflict (device_id, seq) do nothing;
  return contiguous_from('public.lock_events', p_device, v_min);
end;
$$;

create or replace function public.ingest_tap(p_device text, p_seq bigint, p_ts bigint, p_uid text)
returns void
language plpgsql security definer set search_path = public
as $$
declare
  v_uid text := upper(p_uid);
begin
  insert into card_taps (device_id, seq, uid, ts) values (p_device, p_seq, v_uid, to_ts(p_ts))
  on conflict (device_id, seq) do nothing;
  insert into rfid_cards (uid, status) values (v_uid, 'unassigned') on conflict (uid) do nothing;
end;
$$;

create or replace function public.ingest_status(p_device text, p_status jsonb)
returns jsonb
language plpgsql security definer set search_path = public
as $$
declare
  r devices;
begin
  insert into device_status (device_id, fill_plastic, fill_paper, fill_metal, fill_unknown,
                             batt_v, load_ma, solar_ma, rssi, backlog)
  values (p_device,
          (p_status -> 'fill' ->> 0)::smallint, (p_status -> 'fill' ->> 1)::smallint,
          (p_status -> 'fill' ->> 2)::smallint, (p_status -> 'fill' ->> 3)::smallint,
          (p_status ->> 'batt_v')::real, (p_status ->> 'load_ma')::real, (p_status ->> 'solar_ma')::real,
          (p_status ->> 'rssi')::smallint, (p_status ->> 'backlog')::int);
  update devices set fw_version = coalesce(p_status ->> 'fw', fw_version),
                     model_version = coalesce(p_status ->> 'model', model_version)
  where id = p_device
  returning * into r;
  return jsonb_build_object('config_version', r.config_version, 'cards_version', r.cards_version,
                            'time', floor(extract(epoch from now()))::bigint);
end;
$$;

create or replace function public.ingest_alert(p_device text, p_type text, p_detail text)
returns void
language plpgsql security definer set search_path = public
as $$
declare
  v_detail text := coalesce(p_detail, '');
  v_type text;
  v_what text;
begin
  if p_type = 'CLEAR' then
    -- detail: "BIN_FULL plastic" | "LOW_BATT" | "FAULT camera"
    v_type := split_part(v_detail, ' ', 1);
    v_what := split_part(v_detail, ' ', 2);
    update alerts set resolved_at = now()
    where device_id = p_device and resolved_at is null and type = v_type
      and (v_what = '' or split_part(detail, ' ', 1) = v_what);
    return;
  end if;
  -- one open alert per (type, first word of detail): resends and repeats don't pile up
  if exists (select 1 from alerts where device_id = p_device and resolved_at is null and type = p_type
             and split_part(detail, ' ', 1) = split_part(v_detail, ' ', 1)) then
    return;
  end if;
  insert into alerts (device_id, type, detail) values (p_device, p_type, v_detail);
end;
$$;

create or replace function public.device_config(p_device text)
returns jsonb
language sql stable security definer set search_path = public
as $$
  select default_device_config() || d.config || jsonb_build_object('version', d.config_version)
  from devices d where d.id = p_device;
$$;

create or replace function public.device_cards(p_device text)
returns jsonb
language sql stable security definer set search_path = public
as $$
  select jsonb_build_object(
    'version', (select cards_version from devices where id = p_device),
    'cards', coalesce(jsonb_agg(jsonb_build_object(
        'uid', c.uid,
        'user_ref', coalesce(p.student_no, 'admin'),
        'name', left(p.full_name, 16),
        'role', p.role::text,
        'points', coalesce(b.balance, 0),
        'progress', coalesce(b.progress, 0)) order by c.uid), '[]'::jsonb))
  from rfid_cards c
  join profiles p on p.id = c.user_id
  left join student_balances b on b.user_id = p.id
  where c.status = 'active';
$$;

-- Device RPCs are for the service role only.
revoke execute on function public.device_auth(text, text) from public, anon, authenticated;
revoke execute on function public.contiguous_from(regclass, text, bigint) from public, anon, authenticated;
revoke execute on function public.ingest_events(text, jsonb) from public, anon, authenticated;
revoke execute on function public.ingest_lock(text, jsonb) from public, anon, authenticated;
revoke execute on function public.ingest_tap(text, bigint, bigint, text) from public, anon, authenticated;
revoke execute on function public.ingest_status(text, jsonb) from public, anon, authenticated;
revoke execute on function public.ingest_alert(text, text, text) from public, anon, authenticated;
revoke execute on function public.device_config(text) from public, anon, authenticated;
revoke execute on function public.device_cards(text) from public, anon, authenticated;
revoke execute on function public.award_points(uuid) from public, anon, authenticated;
grant execute on function public.device_auth(text, text) to service_role;
grant execute on function public.ingest_events(text, jsonb) to service_role;
grant execute on function public.ingest_lock(text, jsonb) to service_role;
grant execute on function public.ingest_tap(text, bigint, bigint, text) to service_role;
grant execute on function public.ingest_status(text, jsonb) to service_role;
grant execute on function public.ingest_alert(text, text, text) to service_role;
grant execute on function public.device_config(text) to service_role;
grant execute on function public.device_cards(text) to service_role;
grant execute on function public.award_points(uuid) to service_role;
