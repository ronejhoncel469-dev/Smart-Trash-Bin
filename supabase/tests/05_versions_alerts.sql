-- cards_version / config_version bumps, status reply, alerts + CLEAR, taps.
do $$
declare
  v_cards int;
  v_cfg int;
  reply jsonb;
  cfg jsonb;
  cards jsonb;
begin
  select cards_version, config_version into v_cards, v_cfg from public.devices where id = 'BIN-001';

  update public.devices set config = config || '{"min_conf":0.8}' where id = 'BIN-001';
  perform pg_temp.check((select config_version from public.devices where id = 'BIN-001') = v_cfg + 1, 'config bump');
  update public.devices set name = 'Renamed' where id = 'BIN-001';
  perform pg_temp.check((select config_version from public.devices where id = 'BIN-001') = v_cfg + 1,
                        'no bump for other columns');
  cfg := public.device_config('BIN-001');
  perform pg_temp.check((cfg ->> 'min_conf')::numeric = 0.8, 'override applied');
  perform pg_temp.check((cfg ->> 'metal_min_conf')::numeric = 0.6, 'defaults kept');
  perform pg_temp.check((cfg ->> 'version')::int = v_cfg + 1, 'version in config reply');

  -- a tap of an unknown card creates an unassigned card: no cards_version bump
  perform public.ingest_tap('BIN-001', 1, 1765000000, 'cafe0001');
  perform pg_temp.check(exists (select 1 from public.rfid_cards where uid = 'CAFE0001' and status = 'unassigned'),
                        'tap registers an unassigned card');
  perform pg_temp.check((select cards_version from public.devices where id = 'BIN-001') = v_cards,
                        'unassigned card does not bump');
  perform public.ingest_tap('BIN-001', 1, 1765000000, 'cafe0001');
  perform pg_temp.check((select count(*) from public.card_taps) = 1, 'duplicate tap ignored');

  -- assigning it does
  perform public.assign_card('CAFE0001', '00000000-0000-4000-8000-000000000103');
  perform pg_temp.check((select cards_version from public.devices where id = 'BIN-001') > v_cards, 'cards bump');
  cards := public.device_cards('BIN-001');
  perform pg_temp.check(jsonb_array_length(cards -> 'cards') = 7, 'active cards only (7)');
  perform pg_temp.check(not exists (select 1 from jsonb_array_elements(cards -> 'cards') c
                                    where length(c ->> 'name') > 16), 'names <= 16 chars');

  reply := public.ingest_status('BIN-001', '{"fill":[10,20,30,40],"batt_v":12.6,"load_ma":350,
           "solar_ma":900,"rssi":-71,"fw":"main-1.0.0","model":"ei-1179211-v11","backlog":0}');
  perform pg_temp.check(reply ? 'config_version' and reply ? 'cards_version' and reply ? 'time', 'status reply');
  perform pg_temp.check((select fill_metal from public.device_overview where id = 'BIN-001') = 30, 'overview fill');
  perform pg_temp.check((select model_version from public.devices where id = 'BIN-001') = 'ei-1179211-v11', 'model');

  -- alerts: repeats collapse, CLEAR resolves the matching one only
  perform public.ingest_alert('BIN-001', 'BIN_FULL', 'plastic 87%');
  perform public.ingest_alert('BIN-001', 'BIN_FULL', 'plastic 91%');
  perform public.ingest_alert('BIN-001', 'BIN_FULL', 'metal 86%');
  perform public.ingest_alert('BIN-001', 'LOW_BATT', '12.10V');
  perform pg_temp.check((select count(*) from public.alerts where resolved_at is null) = 3, '3 open alerts');
  perform public.ingest_alert('BIN-001', 'CLEAR', 'BIN_FULL plastic');
  perform pg_temp.check((select count(*) from public.alerts where resolved_at is null and type = 'BIN_FULL') = 1,
                        'only the plastic alert cleared');
  perform public.ingest_alert('BIN-001', 'CLEAR', 'LOW_BATT');
  perform pg_temp.check((select count(*) from public.alerts where resolved_at is null) = 1, 'LOW_BATT cleared');

  -- device auth
  perform pg_temp.check(public.device_auth('BIN-001', 'dc77b3901581e02c8d8fcbc19ce6ee635f9a734e326e55afde288ed3fd35589c'),
                        'dev key accepted');
  perform pg_temp.check(not public.device_auth('BIN-001', repeat('0', 64)), 'wrong key rejected');
  perform pg_temp.check(not public.device_auth('BIN-999', repeat('0', 64)), 'unknown device rejected');
  perform pg_temp.check((select online from public.device_overview where id = 'BIN-001'), 'online after auth');
end $$;
