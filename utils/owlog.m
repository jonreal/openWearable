function trial = owlog(file)
% OWLOG  Read an openWearable trial: the data log, its settings and its event log.
%
%   trial = owlog('datalog/my_trial')
%
%   trial.fs_hz      loop rate from the header (Hz)
%   trial.config     settings in use when recording began (a struct)
%   trial.fields     column names, in file order (cell array)
%   trial.data       a table with one variable per column, e.g. trial.data.frame
%   trial.t          seconds since the first record, from the frame counter
%   trial.gaps       number of places where the frame counter skips
%   trial.events     the event log: a struct array with fields frame, time_s,
%                    event, and (where they apply) name, value, code, core, ...
%   trial.header     the ASCII header, as text
%
%   A log is an ASCII header ('#' lines ending in '#DATA'), then fixed-size
%   little-endian binary records. Fixed-point columns (fix16, Q16.16) are returned
%   as doubles. The event log is the file <file>.events beside it, one JSON object
%   per line; trial.events is empty if there is none.
%
%   Example: mark every accepted setting change on a plot of the echo column
%     trial = owlog('datalog/my_trial');
%     plot(trial.t, trial.data.setpoint); hold on
%     set_events = trial.events(strcmp({trial.events.event}, 'set'));
%     xline(([set_events.frame] - double(trial.data.frame(1))) / trial.fs_hz)

  raw = fileread_bytes(file);
  marker = uint8(sprintf('#DATA\n'));
  cut = strfind(raw, marker);
  if isempty(cut)
    error('owlog:format', '%s: no #DATA line; not an openWearable log', file);
  end
  header = char(raw(1:cut(1) - 1));
  body   = raw(cut(1) + numel(marker):end);

  tok = regexp(header, '#fields:\s*(\S+)', 'tokens', 'once', 'lineanchors');
  siz = regexp(header, '#record_bytes:\s*(\d+)', 'tokens', 'once', 'lineanchors');
  if isempty(tok) || isempty(siz)
    error('owlog:format', '%s: header has no #fields or #record_bytes line', file);
  end
  pairs = regexp(strsplit(tok{1}, ','), ':', 'split');
  names = cellfun(@(p) p{1}, pairs, 'UniformOutput', false);
  types = cellfun(@(p) p{2}, pairs, 'UniformOutput', false);
  record_bytes = str2double(siz{1});

  % MATLAB class and width in bytes of each type in the header
  known = struct('u8', {{'uint8', 1}}, 'i8', {{'int8', 1}}, 'u16', {{'uint16', 2}}, 'i16', {{'int16', 2}}, ...
                 'u32', {{'uint32', 4}}, 'i32', {{'int32', 4}}, 'u64', {{'uint64', 8}}, 'i64', {{'int64', 8}}, ...
                 'f32', {{'single', 4}}, 'f64', {{'double', 8}}, 'fix16', {{'int32', 4}});
  widths = cellfun(@(t) known.(t){2}, types);
  if sum(widths) ~= record_bytes
    error('owlog:format', '%s: fields add up to %d bytes, header says %d', file, sum(widths), record_bytes);
  end

  n = floor(numel(body) / record_bytes);        % a log cut short mid-record loses only that record
  rec = reshape(body(1:n * record_bytes), record_bytes, n);
  data = table();
  offset = 0;
  for k = 1:numel(names)
    bytes = rec(offset + (1:widths(k)), :);
    col = typecast(bytes(:), known.(types{k}){1});   % the files and MATLAB are both little-endian
    if strcmp(types{k}, 'fix16')
      col = double(col) / 65536;
    end
    data.(names{k}) = col;
    offset = offset + widths(k);
  end

  trial.file   = file;
  trial.header = header;
  trial.fields = names;
  trial.data   = data;
  fs = regexp(header, '^#fs_hz:\s*(\d+)', 'tokens', 'once', 'lineanchors');
  trial.fs_hz  = str2double(fs);
  frame = double(data.frame);
  trial.t      = (frame - frame(1)) / trial.fs_hz;
  trial.gaps   = sum(diff(frame) ~= 1);

  % the event log: one JSON object per line; different events have different members
  trial.events = struct('frame', {}, 'time_s', {}, 'event', {});
  events_file = [file '.events'];
  if isfile(events_file)
    lines = strsplit(strtrim(fileread(events_file)), newline);
    for k = 1:numel(lines)
      if isempty(strtrim(lines{k})), continue, end
      e = jsondecode(lines{k});
      f = fieldnames(e);
      for j = 1:numel(f)
        trial.events(k).(f{j}) = e.(f{j});
      end
    end
  end

  cfg = regexp(header, '^#+config:\s*(\{.*\})\s*$', 'tokens', 'once', 'lineanchors', 'dotexceptnewline');
  if ~isempty(cfg)
    trial.config = jsondecode(cfg{1});
  elseif ~isempty(trial.events) && isfield(trial.events, 'config') && ~isempty(trial.events(1).config)
    trial.config = trial.events(1).config;
  else
    trial.config = struct();
  end
end

function bytes = fileread_bytes(file)
  fid = fopen(file, 'r');
  if fid < 0
    error('owlog:open', 'cannot open %s', file);
  end
  bytes = fread(fid, inf, '*uint8')';
  fclose(fid);
end
