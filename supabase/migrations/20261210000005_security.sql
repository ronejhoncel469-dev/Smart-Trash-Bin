-- Security fix: visitors who are not signed in could call assign_card and
-- mark_card_lost. Supabase grants EXECUTE on new functions to anon (and PUBLIC),
-- and both functions only checked for an admin when auth.uid() was set, so an
-- anonymous call skipped the check. Two layers now:
--   1. no EXECUTE for anon / PUBLIC on the card, points and leaderboard RPCs;
--   2. the card functions refuse every caller that is not an admin, the
--      service role, or a direct database session (no JWT at all).

-- Who may manage cards: admins, the service role (server code), or a session
-- without any JWT (SQL editor, migrations, tests). Anonymous and student JWTs
-- are refused.
create or replace function public.can_manage_cards()
returns boolean
language sql stable security definer set search_path = public
as $$
  select case coalesce(nullif(current_setting('request.jwt.claims', true), '')::jsonb ->> 'role', '')
           when '' then true
           when 'service_role' then true
           else public.is_admin()
         end;
$$;
revoke execute on function public.can_manage_cards() from public, anon, authenticated;
grant execute on function public.can_manage_cards() to service_role;

create or replace function public.assign_card(p_uid text, p_user uuid)
returns int  -- points awarded by the backfill
language plpgsql security definer set search_path = public
as $$
declare
  v_uid text := upper(regexp_replace(p_uid, '[^0-9A-Fa-f]', '', 'g'));
  v_status card_status;
begin
  if not can_manage_cards() then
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
  if not can_manage_cards() then
    raise exception 'admin only' using errcode = '42501';
  end if;
  update rfid_cards set status = 'lost' where uid = upper(p_uid);
end;
$$;

revoke execute on function public.assign_card(text, uuid) from public, anon;
revoke execute on function public.mark_card_lost(text) from public, anon;
revoke execute on function public.record_points(uuid, int, public.ledger_reason, text) from public, anon;
revoke execute on function public.leaderboard(text, text, int) from public, anon;
grant execute on function public.assign_card(text, uuid) to authenticated, service_role;
grant execute on function public.mark_card_lost(text) to authenticated, service_role;
grant execute on function public.record_points(uuid, int, public.ledger_reason, text) to authenticated, service_role;
grant execute on function public.leaderboard(text, text, int) to authenticated, service_role;

-- ---------------------------------------------------------------------------
-- Supabase security advisor clean-up

-- Fixed search_path for the remaining helper functions (lint 0011).
alter function public.default_device_config() set search_path = public;
alter function public.counts_for_points(text, smallint) set search_path = public;
alter function public.trg_bump_config_version() set search_path = public;
alter function public.to_ts(bigint) set search_path = public;

-- Not callable over the API by visitors who are not signed in. is_admin()
-- stays executable for signed-in users because the RLS policies call it.
-- Trigger functions are never called directly; a trigger runs its function
-- without checking EXECUTE.
revoke execute on function public.is_admin() from public, anon;
grant execute on function public.is_admin() to authenticated, service_role;
revoke execute on function public.trg_bump_cards_version() from public, anon, authenticated;
revoke execute on function public.trg_disposal_award() from public, anon, authenticated;
revoke execute on function public.trg_bump_config_version() from public, anon, authenticated;

-- ---------------------------------------------------------------------------
-- Supabase performance advisor clean-up (same access rules as before)

-- auth.uid() / is_admin() once per query instead of once per row (lint 0003).
alter policy profiles_self_read on public.profiles
  using (id = (select auth.uid()) or (select public.is_admin()));
alter policy cards_read on public.rfid_cards
  using (user_id = (select auth.uid()) or (select public.is_admin()));
alter policy events_read on public.disposal_events
  using (user_id = (select auth.uid()) or (select public.is_admin()));
alter policy ledger_read on public.points_ledger
  using (user_id = (select auth.uid()) or (select public.is_admin()));

-- rfid_cards: one SELECT policy (cards_read already covers admins), admin writes split out.
drop policy if exists cards_admin_write on public.rfid_cards;
drop policy if exists cards_admin_insert on public.rfid_cards;
drop policy if exists cards_admin_update on public.rfid_cards;
drop policy if exists cards_admin_delete on public.rfid_cards;
create policy cards_admin_insert on public.rfid_cards for insert to authenticated
  with check ((select public.is_admin()));
create policy cards_admin_update on public.rfid_cards for update to authenticated
  using ((select public.is_admin())) with check ((select public.is_admin()));
create policy cards_admin_delete on public.rfid_cards for delete to authenticated
  using ((select public.is_admin()));

-- Indexes for the foreign keys that had none (lint 0001).
create index if not exists alerts_resolved_by_idx on public.alerts (resolved_by);
create index if not exists lock_events_admin_user_id_idx on public.lock_events (admin_user_id);
create index if not exists points_ledger_by_admin_idx on public.points_ledger (by_admin);
