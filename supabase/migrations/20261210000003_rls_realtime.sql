-- Row level security: students see only their own rows, admins see and edit
-- everything. Devices never touch tables directly: the API uses the
-- service-role key (which bypasses RLS) and the ingest_* functions.

alter table public.app_settings enable row level security;
alter table public.profiles enable row level security;
alter table public.rfid_cards enable row level security;
alter table public.devices enable row level security;
alter table public.device_status enable row level security;
alter table public.disposal_events enable row level security;
alter table public.points_ledger enable row level security;
alter table public.lock_events enable row level security;
alter table public.card_taps enable row level security;
alter table public.alerts enable row level security;

-- app_settings: everyone signed in reads, admins edit
create policy app_settings_read on public.app_settings for select to authenticated using (true);
create policy app_settings_admin on public.app_settings for update to authenticated
  using (public.is_admin()) with check (public.is_admin());

-- profiles
create policy profiles_self_read on public.profiles for select to authenticated
  using (id = auth.uid() or public.is_admin());
create policy profiles_admin_insert on public.profiles for insert to authenticated with check (public.is_admin());
create policy profiles_admin_update on public.profiles for update to authenticated
  using (public.is_admin()) with check (public.is_admin());
create policy profiles_admin_delete on public.profiles for delete to authenticated using (public.is_admin());

-- rfid_cards
create policy cards_read on public.rfid_cards for select to authenticated
  using (user_id = auth.uid() or public.is_admin());
create policy cards_admin_write on public.rfid_cards for all to authenticated
  using (public.is_admin()) with check (public.is_admin());

-- disposal_events
create policy events_read on public.disposal_events for select to authenticated
  using (user_id = auth.uid() or public.is_admin());

-- points_ledger (writes go through record_points / award_points)
create policy ledger_read on public.points_ledger for select to authenticated
  using (user_id = auth.uid() or public.is_admin());

-- admin-only tables
create policy devices_admin_read on public.devices for select to authenticated using (public.is_admin());
create policy devices_admin_update on public.devices for update to authenticated
  using (public.is_admin()) with check (public.is_admin());
create policy status_admin on public.device_status for select to authenticated using (public.is_admin());
create policy lock_admin on public.lock_events for select to authenticated using (public.is_admin());
create policy taps_admin on public.card_taps for select to authenticated using (public.is_admin());
create policy alerts_admin_read on public.alerts for select to authenticated using (public.is_admin());
create policy alerts_admin_update on public.alerts for update to authenticated
  using (public.is_admin()) with check (public.is_admin());

-- Column-level guard: admins may edit device settings, never the key hash
-- (rotating the key goes through the API, which uses the service role).
revoke update on public.devices from authenticated;
grant update (name, location, config, enroll_mode_until) on public.devices to authenticated;

grant select on public.student_balances to authenticated;
grant select on public.device_overview to authenticated;
grant execute on function public.leaderboard(text, text, int) to authenticated;
grant execute on function public.assign_card(text, uuid) to authenticated;
grant execute on function public.mark_card_lost(text) to authenticated;
grant execute on function public.record_points(uuid, int, public.ledger_reason, text) to authenticated;

-- Realtime: new rows reach the dashboards within ~1-2 s (RLS still applies).
do $$
begin
  if not exists (select 1 from pg_publication where pubname = 'supabase_realtime') then
    create publication supabase_realtime;
  end if;
end $$;
alter publication supabase_realtime add table
  public.disposal_events, public.device_status, public.alerts, public.lock_events, public.card_taps,
  public.points_ledger;
