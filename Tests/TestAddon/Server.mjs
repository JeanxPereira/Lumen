// An addon to test against: Big Buck Bunny (Creative Commons), a made-up series, and media that fails in every way a network does.
//   node TestAddon/Server.mjs [port] [folder with the clips]
// It needs nothing but Node. Install http://127.0.0.1:7000/manifest.json, in Lumen or in Stremio.
import { createServer } from 'node:http';
import { createServer as createSecureServer } from 'node:https';
import { createReadStream, existsSync, readFileSync, statSync } from 'node:fs';
import { join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const BUNNY = 'http://distribution.bbb3d.renderfarming.net/video/mp4/bbb_sunflower_1080p_30fps_normal.mp4';

export const manifest = {
    id: 'org.lumen.testaddon', version: '1.0.0', name: 'Lumen Test Addon', description: 'Free films and broken connections',
    types: ['movie', 'series'], idPrefixes: ['tt', 'lumen:'],
    resources: ['catalog', 'stream', 'subtitles', 'player', { name: 'meta', types: ['movie', 'series'], idPrefixes: ['lumen:'] }],
    catalogs: [
        { type: 'movie', id: 'free', name: 'Free films', extra: [{ name: 'skip' }, { name: 'genre', options: ['Animation', 'Test'] }] },
        { type: 'movie', id: 'find', name: 'Search', extra: [{ name: 'search', isRequired: true }] },
        { type: 'series', id: 'shows', name: 'Shows' },
    ],
    behaviorHints: { configurable: true },
};

const bunny = { id: 'tt1254207', type: 'movie', name: 'Big Buck Bunny', releaseInfo: '2008', genres: ['Animation'], poster: 'https://images.metahub.space/poster/small/tt1254207/img' };
const clip = { id: 'lumen:clip', type: 'movie', name: 'Test Clip', releaseInfo: 2026, genres: ['Test'] };
const filler = Array.from({ length: 148 }, (_, i) => ({ id: `lumen:filler${i}`, type: 'movie', name: `Filler ${i}`, genres: ['Test'] }));
const films = [bunny, clip, ...filler];
const show = {
    id: 'lumen:show', type: 'series', name: 'The Test Show',
    videos: [
        { id: 'lumen:show:0:1', title: 'A special', season: 0, episode: 1, released: '2020-06-01T00:00:00.000Z' },
        { id: 'lumen:show:2:1', title: 'Third', season: 2, episode: 1, released: '2021-01-01T00:00:00.000Z' },
        { id: 'lumen:show:1:2', title: 'Second', season: 1, episode: 2, released: '2020-01-08T00:00:00.000Z' },
        { id: 'lumen:show:1:1', title: 'First', season: 1, episode: 1, released: '2020-01-01T00:00:00.000Z' },
        { id: 'lumen:show:2:2', title: 'Not yet', season: 2, episode: 2, released: '2999-01-01T00:00:00.000Z' },
    ],
};

// Its streams come with what is told of it; no catalogue lists it.
const within = { id: 'lumen:within', type: 'movie', name: 'Within', videos: [{ id: 'lumen:within:film', title: 'Film', streams: [{ name: 'within', url: 'http://127.0.0.1/clip.mp4' }] }] };

// A film with the lists real addons give: pictographs, flags, bold letters. No catalogue lists it either.
const many = { id: 'lumen:many', type: 'movie', name: 'Many Versions', releaseInfo: '2024' };
function versions(origin) {
    const at = (name, title, hints = {}, path = 'clip.mp4') => ({ name, title, url: `${origin}/media/${path}`, behaviorHints: hints });
    return [
        at('[RD+] Finder\n4k DV | HDR', 'Many.Versions.2024.2160p.UHD.BluRay.REMUX.DV.HDR10.HEVC.TrueHD.7.1.Atmos-GROUP\n\u{1F464} 89 \u{1F4BE} 70.1 GB \u2699\uFE0F Tracker\nMulti Audio / \u{1F1EC}\u{1F1E7} / \u{1F1E7}\u{1F1F7}', { filename: 'many-remux.mkv', bingeGroup: 'finder|4k|remux' }),
        at('[RD+] Finder\n1080p', 'Many.Versions.2024.1080p.WEB-DL.DDP5.1.H.264-GROUP.mkv\n\u{1F464} 1 \u{1F4BE} 8.42 GB', { filename: 'Many.Versions.2024.1080p.WEB-DL.DDP5.1.H.264-GROUP.mkv', bingeGroup: 'finder|1080p' }),
        at('\u{1D5D9}\u{1D5DB}\u{1D5D7} \u26A1', '\u{1F4C1} Many Versions (2024) 1080p BluRay x265 10bit\n\u{1F4E6} 2.1 GB / 14 GB', {}, 'gone.mp4'),
        at('720p', '', { filename: 'Many.Versions.2024.720p.HDTV.x264.mkv', videoSize: 943718400 }),
        at('CDN', ''),
        { name: 'Finder\n1080p', title: 'Many.Versions.2024.1080p\n\u{1F464} 512', infoHash: '0123456789abcdef0123456789abcdef01234567' },
    ];
}

// The answer to a request; undefined: 404.
function answer(origin, resource, type, id, extra) {
    if (resource === 'catalog') {
        if (type === 'series' && id === 'shows') return { metas: [{ id: show.id, type: show.type, name: show.name }] };
        if (type === 'movie' && id === 'find') return { metas: films.filter((film) => film.name.toLowerCase().includes((extra.get('search') ?? '').toLowerCase())) };
        if (type !== 'movie' || id !== 'free') return undefined;
        const skip = Number(extra.get('skip') ?? 0);
        return { metas: films.filter((film) => !extra.has('genre') || film.genres.includes(extra.get('genre'))).slice(skip, skip + 100) };
    }
    if (resource === 'meta') return { meta: [show, within, many, ...films].find((item) => item.id === id && item.type === type) ?? null };
    if (resource === 'stream') {
        const clipOf = (name, path, hints = {}) => ({ name, title: path, url: `${origin}/media/${path}`, behaviorHints: { bingeGroup: `lumen-${name}`, ...hints } });
        const streams = [clipOf('360p', 'clip.mp4', { filename: 'clip.mp4', videoSize: 1234 }), clipOf('hls', 'hls/index.m3u8')];
        if (id === bunny.id) return { streams: [{ name: '1080p', description: 'Blender Foundation, CC BY 3.0', url: BUNNY, behaviorHints: { notWebReady: true, filename: 'bbb_sunflower_1080p_30fps_normal.mp4' } }, ...streams], cacheMaxAge: 3600 };
        if (id === clip.id) return { streams: [...streams, clipOf('guarded', 'guarded.mp4', { notWebReady: true, proxyHeaders: { request: { 'X-Lumen-Key': 'open', Referer: 'https://example.org/' } } })] };
        if (id === many.id) return { streams: versions(origin) };
        return { streams: id.startsWith('lumen:show:') ? streams : [] };
    }
    if (resource === 'subtitles' && id === many.id) {
        // As OpenSubtitles' addon lists them: a language is there many times, by codes of its own.
        const one = (language, file, i) => ({ id: `${language}-${i}`, lang: language, url: `${origin}/media/${file}?${language}${i}`, ...(language === 'pob' && { subtitleFileName: `Many.Versions.2024.${['720p.HDTV.x264', '2160p.UHD.BluRay.REMUX.HEVC.TrueHD.7.1.Atmos', '1080p.WEB-DL.H.264'][i % 3]}-GROUP.srt` }) });
        const languages = ['ara', 'eng', 'pob', 'fre', 'ger', 'pob', 'por', 'eng', 'spl', 'ita', 'jpn', 'pob', 'zht', 'xyz'];
        return { subtitles: [...languages.map((language, i) => one(language, language === 'pob' ? 'latin.srt' : 'clip.srt', i)), one('dut', 'page.srt', 0), one('dut', 'gone.srt', 1), one('dut', 'local.m3u8', 2)] };
    }
    if (resource === 'subtitles') return { subtitles: [{ id: 'en', lang: 'eng', url: `${origin}/media/clip.srt` }] };
    if (resource === 'player') return {};
    return undefined;
}

// `log` has every request as it arrived.
export async function start(port, folder) {
    const log = [], seen = new Map();
    let secure;
    const handle = (request, response) => {
        const origin = `${request.socket.encrypted ? 'https' : 'http'}://${request.headers.host}`;
        log.push({ url: request.url, headers: request.headers });
        const [path, query] = request.url.split('?');
        const count = (seen.get(path) ?? 0) + 1;
        seen.set(path, count);
        const send = (status, body, headers = {}) => {
            response.writeHead(status, { 'Access-Control-Allow-Origin': '*', 'Content-Type': 'application/json', ...headers });
            response.end(typeof body === 'string' ? body : JSON.stringify(body));
        };
        if (path === '/log') return send(200, log);
        if (path.startsWith('/media/')) return media(request, response, path.slice(7), count, secure.address().port, folder);
        // Addons that fail, each with a manifest that is good.
        const fault = path.match(/^\/fault\/(\w+)\/(.*)$/);
        if (fault && fault[2] !== 'manifest.json') {
            switch (fault[1]) {
            case 'stall': return;   // never answers
            case 'server': return send(500, { err: 'broken' });
            case 'html': return send(200, '<!DOCTYPE html><title>Down</title>', { 'Content-Type': 'text/html' });
            case 'huge': return send(200, `{"streams":[{"url":"http://x/${'a'.repeat(200000)}"}]}`);
            case 'cut': response.writeHead(200, { 'Content-Length': 1000 }); response.write('{"streams":['); return setTimeout(() => response.destroy(), 50);
            case 'moved': return send(307, '', { Location: '/' + fault[2] });
            case 'loop': return send(302, '', { Location: path });
            case 'local': return send(302, '', { Location: pathToFileURL(resolve(folder, 'clip.srt')).href });
            }
        }
        // A configured addon has its settings in its address: /{settings}/manifest.json.
        const rest = path.replace(/^\/(fault|settings)\/[^/]*/, '');
        if (rest === '/manifest.json') return send(200, manifest);
        const parts = rest.match(/^\/([^/]+)\/([^/]+)\/([^/]+?)(?:\/([^/]+))?\.json$/);
        const body = parts && answer(origin, ...parts.slice(1, 4).map(decodeURIComponent), new URLSearchParams((parts[4] ?? '').replaceAll('+', '%2B')));
        return body === undefined || !parts ? send(404, 'Cannot GET', { 'Content-Type': 'text/html' }) : send(200, body, query ? { 'X-Query': query } : {});
    };
    const listening = (server, at) => new Promise((done) => server.listen(at, '127.0.0.1', () => done(server)));
    // The same over https, with a certificate nobody vouches for (its key is in the repository: it is worth nothing).
    const own = (name) => readFileSync(fileURLToPath(new URL(name, import.meta.url)));
    secure = await listening(createSecureServer({ key: own('untrusted.key'), cert: own('untrusted.crt') }, handle), 0);
    const server = await listening(createServer(handle), port);
    return { log, port: server.address().port, securePort: secure.address().port };
}

function media(request, response, name, count, securePort, folder) {
    if (name.startsWith('low/')) name = name.replace('low/', 'hls/');   // the playlist's other quality
    const ways = {
        'moved.mp4': () => response.writeHead(302, { Location: '/media/clip.mp4' }).end(),
        'expired.mp4': () => response.writeHead(403).end(),
        'gone.mp4': () => response.writeHead(404).end(),
        'page.mp4': () => response.writeHead(200, { 'Content-Type': 'text/html' }).end('<!DOCTYPE html><title>Sign in</title>'.repeat(50)),
        // Subtitles in Windows' Latin letters.
        'latin.srt': () => response.writeHead(200).end(Buffer.from('1\r\n00:00:01,000 --> 00:00:29,000\r\nLegenda em portugu\xEAs: a\xE7\xE3o\r\n', 'latin1')),
        'page.srt': () => response.writeHead(200, { 'Content-Type': 'text/html' }).end('<!DOCTYPE html><title>Sign in</title>'.repeat(50)),
        'silent.mp4': () => {},
        'guarded.mp4': () => (request.headers['x-lumen-key'] === 'open' && request.headers.referer === 'https://example.org/' ? file('clip.mp4') : response.writeHead(403).end()),
        'dropping.mp4': () => file('clip.mp4', { drop: 700_000 }),                  // each connection is cut, the next goes on
        'lost.mp4': () => (count === 1 ? file('clip.mp4', { drop: 700_000 }) : request.socket.destroy()),
        // The formats end differently when the connection does. A .ts is opened with its first 5 MB.
        'lost.mkv': () => (count === 1 ? file('clip.mkv', { drop: 700_000 }) : request.socket.destroy()),
        'lost.ts': () => (count === 1 ? file('clip.ts', { drop: 6_000_000 }) : request.socket.destroy()),
        'lost.avi': () => (count === 1 ? file('clip.avi', { drop: 700_000 }) : request.socket.destroy()),
        'stalled.avi': () => file('clip.avi', { stall: 700_000 }),
        'stalled.mkv': () => file('clip.mkv', { stall: 700_000 }),
        'stalled.ts': () => file('clip.ts', { stall: 6_000_000 }),
        'stalling.mp4': () => file('clip.mp4', { stall: count === 1 ? 700_000 : undefined }),   // the first goes silent
        'stalled.mp4': () => file('clip.mp4', { stall: 700_000 }),
        'whole.mp4': () => file('clip.mp4', { ranges: false }),
        'master.m3u8': () => response.writeHead(200, { 'Content-Type': 'application/vnd.apple.mpegurl' }).end('#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=2000000\nhls/index.m3u8\n#EXT-X-STREAM-INF:BANDWIDTH=500000\nlow/index.m3u8\n'),
        // A playlist that asks for a file of the computer's, and one whose segments come with a certificate that is not valid.
        'local.m3u8': () => playlist(pathToFileURL(resolve(folder, 'hls', 'index0.ts')).href),
        'badcertificate.m3u8': () => playlist(`https://127.0.0.1:${securePort}/media/hls/index0.ts`),
    };
    const playlist = (segment) => response.writeHead(200, { 'Content-Type': 'application/vnd.apple.mpegurl' }).end(`#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXTINF:2,\n${segment}\n#EXT-X-ENDLIST\n`);
    const file = (which, { drop, stall, ranges = true } = {}) => {
        const from = join(folder, which);
        if (which.includes('..') || !existsSync(from)) return response.writeHead(404).end();
        const size = statSync(from).size;
        const range = ranges && request.headers.range?.match(/^bytes=(\d+)-(\d*)$/);
        const first = range ? Number(range[1]) : 0, last = range && range[2] ? Math.min(Number(range[2]), size - 1) : size - 1;
        if (first >= size) return response.writeHead(416, { 'Content-Range': `bytes */${size}` }).end();
        response.writeHead(range ? 206 : 200, { 'Content-Type': which.endsWith('.m3u8') ? 'application/vnd.apple.mpegurl' : 'video/mp4', 'Content-Length': last - first + 1, ...(ranges && { 'Accept-Ranges': 'bytes' }), ...(range && { 'Content-Range': `bytes ${first}-${last}/${size}` }) });
        const most = drop ?? stall;
        if (most === undefined || last - first < most) return createReadStream(from, { start: first, end: last }).pipe(response);
        response.write(readFileSync(from).subarray(first, first + most), () => drop && response.destroy());
    };
    return (ways[name] ?? (() => file(name)))();
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
    const { port } = await start(Number(process.argv[2] ?? 7000), process.argv[3] ?? '.');
    console.log(`http://127.0.0.1:${port}/manifest.json`);
}
