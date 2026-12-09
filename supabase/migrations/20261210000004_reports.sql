-- Thesis support (TEST_RESULTS.md): ground-truth labels for test sessions and
-- an analysis view that recomputes the vision-only decision next to fusion.

-- During a test session the admin records what the item really was.
alter table public.disposal_events
  add column test_label text check (test_label in ('plastic', 'paper', 'metal', 'unknown'));

grant update (test_label) on public.disposal_events to authenticated;
create policy events_admin_label on public.disposal_events for update to authenticated
  using (public.is_admin()) with check (public.is_admin());

-- vision_class = what the camera alone would have decided with the same thresholds
-- (no inductive sensor). final_class = the fused decision the bin actually used.
create or replace view public.event_analysis
with (security_invoker = true)
as
select
  e.id, e.device_id, e.seq, e.device_ts, e.received_at, e.uid, e.user_id,
  e.fomo_class, e.confidence, e.objects, e.inductive, e.final_class, e.compartment, e.test_label,
  case
    when e.objects >= 2 then 'unknown'
    when e.fomo_class = 'metal'
         and e.confidence >= coalesce((cfg ->> 'metal_min_conf')::real, 0.6) then 'metal'
    when e.fomo_class in ('plastic', 'paper')
         and e.confidence >= coalesce((cfg ->> 'min_conf')::real, 0.7) then e.fomo_class
    else 'unknown'
  end as vision_class,
  e.compartment between 1 and 4 as sorted,
  case when e.device_ts is not null then extract(epoch from (e.received_at - e.device_ts)) end as upload_latency_s
from public.disposal_events e
join public.devices d on d.id = e.device_id
cross join lateral (select public.default_device_config() || d.config as cfg) c;

grant select on public.event_analysis to authenticated;

-- Sync completeness per device: seq range vs rows stored (gaps = missing seqs).
create or replace view public.sync_completeness
with (security_invoker = true)
as
select device_id, min(seq) as first_seq, max(seq) as last_seq, count(*) as stored,
       (max(seq) - min(seq) + 1) - count(*) as missing
from public.disposal_events
group by device_id;

grant select on public.sync_completeness to authenticated;
