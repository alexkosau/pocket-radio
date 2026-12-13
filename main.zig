const std = @import("std");
fn w(comptime s: []const u8) W {
    return comptime blk: {
        @setEvalBranchQuota(100000);
        break :blk std.unicode.utf8ToUtf16LeStringLiteral(s);
    };
}
const W = [*:0]const u16;
const P = *anyopaque;
var db: ?P = null;
extern fn sqlite3_open16(W, *?P) c_int;
extern fn sqlite3_close(?P) c_int;
extern fn sqlite3_busy_timeout(?P, c_int) c_int;
extern fn sqlite3_prepare16_v2(?P, W, c_int, *P, ?P) c_int;
extern fn sqlite3_finalize(P) c_int;
extern fn sqlite3_step(P) c_int;
extern fn sqlite3_bind_int64(P, c_int, i64) c_int;
extern fn sqlite3_bind_text16(P, c_int, W, c_int, ?P) c_int;
extern fn sqlite3_column_int64(P, c_int) i64;
extern fn sqlite3_column_text16(P, c_int) ?W;
extern fn sqlite3_errmsg16(?P) W;
extern fn runUI() void;
extern fn row(i64, W, W, W, W, c_int) void;
pub fn main() void {
    runUI();
}
export fn dbError() W {
    return if (db != null) sqlite3_errmsg16(db) else w("Unable to open PocketRadio.db");
}
export fn shutdownDB() void {
    if (db != null) _ = sqlite3_close(db);
    db = null;
}
fn check(rc: c_int) !void {
    if (rc != 0) return error.SQLite;
}
const Arg = union(enum) { n: i64, t: W };
fn prepare(sql: W, args: []const Arg) !P {
    var s: P = undefined;
    try check(sqlite3_prepare16_v2(db, sql, -1, &s, null));
    errdefer _ = sqlite3_finalize(s);
    for (args, 1..) |a, i| try check(switch (a) {
        .n => |v| sqlite3_bind_int64(s, @intCast(i), v),
        .t => |v| sqlite3_bind_text16(s, @intCast(i), v, -1, null),
    });
    return s;
}
fn exec(comptime sql: []const u8, args: []const Arg) !void {
    const s = try prepare(w(sql), args);
    defer _ = sqlite3_finalize(s);
    if (sqlite3_step(s) != 101) return error.SQLite;
}
fn initialize(path: W) !void {
    try check(sqlite3_open16(path, &db));
    try check(sqlite3_busy_timeout(db, 2000));
    try exec("BEGIN IMMEDIATE", &.{});
    try exec("CREATE TABLE IF NOT EXISTS stations(id INTEGER PRIMARY KEY AUTOINCREMENT,name TEXT NOT NULL,url TEXT NOT NULL UNIQUE,genre TEXT,country TEXT,favorite INTEGER DEFAULT 0)", &.{});
    try exec("CREATE TABLE IF NOT EXISTS prefs(id INTEGER PRIMARY KEY,sort INTEGER,favs INTEGER,selected INTEGER)", &.{});
    try exec("INSERT INTO stations(name,url,genre,country,favorite) SELECT * FROM (VALUES " ++
        "('Groove Salad','https://ice1.somafm.com/groovesalad-128-mp3','Ambient','USA',1)," ++
        "('Drone Zone','https://ice1.somafm.com/dronezone-128-mp3','Ambient','USA',0)," ++
        "('Radio Paradise','https://stream.radioparadise.com/mp3-192','Eclectic','USA',1)," ++
        "('Jazz24','https://knkx-live-a.edge.audiocdn.com/6285_128k','Jazz','USA',0)," ++
        "('Secret Agent','https://ice1.somafm.com/secretagent-128-mp3','Downtempo','USA',0)," ++
        "('FIP','https://icecast.radiofrance.fr/fip-midfi.mp3','Eclectic','France',0)," ++
        "('DEF CON Radio','https://ice1.somafm.com/defcon-128-mp3','Electronic','USA',0)," ++
        "('Lush','https://ice1.somafm.com/lush-128-mp3','Electronica','USA',0)) WHERE NOT EXISTS(SELECT 1 FROM prefs)", &.{});
    try exec("INSERT OR IGNORE INTO prefs VALUES(1,0,0,1)", &.{});
    try exec("UPDATE OR IGNORE stations SET url='https://knkx-live-a.edge.audiocdn.com/6285_128k' WHERE name='Jazz24' AND url='https://live.wostreaming.net/direct/ppm-jazz24mp3-ibc1'", &.{});
    try exec("CREATE TABLE IF NOT EXISTS audio(id INTEGER PRIMARY KEY,volume INTEGER)", &.{});
    try exec("COMMIT", &.{});
}
export fn startDB(path: W, sort: *c_int, fav: *c_int, id: *i64) c_int {
    initialize(path) catch return 0;
    const s = prepare(w("SELECT sort,favs,selected FROM prefs WHERE id=1"), &.{}) catch return 0;
    defer _ = sqlite3_finalize(s);
    if (sqlite3_step(s) != 100) return 0;
    sort.* = @truncate(sqlite3_column_int64(s, 0));
    fav.* = @truncate(sqlite3_column_int64(s, 1));
    id.* = sqlite3_column_int64(s, 2);
    return 1;
}
export fn remember(sort: c_int, fav: c_int, id: i64) c_int {
    exec("UPDATE prefs SET sort=?,favs=?,selected=? WHERE id=1", &.{ .{ .n = sort }, .{ .n = fav }, .{ .n = id } }) catch return 0;
    return 1;
}
export fn saveStation(id: i64, name: W, url: W, genre: W, country: W) i64 {
    const args = [_]Arg{ .{ .t = name }, .{ .t = url }, .{ .t = genre }, .{ .t = country }, .{ .n = id } };
    if (id == 0) {
        exec("INSERT INTO stations(name,url,genre,country) VALUES(?,?,?,?)", args[0..4]) catch return 0;
        const s = prepare(w("SELECT last_insert_rowid()"), &.{}) catch return 0;
        defer _ = sqlite3_finalize(s);
        if (sqlite3_step(s) != 100) return 0;
        return sqlite3_column_int64(s, 0);
    }
    exec("UPDATE stations SET name=?,url=?,genre=?,country=? WHERE id=?", &args) catch return 0;
    return id;
}
export fn modify(id: i64, remove: c_int) c_int {
    const args = [_]Arg{.{ .n = id }};
    if (remove != 0) {
        exec("DELETE FROM stations WHERE id=?", &args) catch return 0;
    } else exec("UPDATE stations SET favorite=1-favorite WHERE id=?", &args) catch return 0;
    return 1;
}
export fn listStations(sort: c_int, fav: c_int) c_int {
    const base = "SELECT id,name,url,genre,country,favorite FROM stations WHERE ?=0 OR favorite=1 ORDER BY ";
    const order = [_]W{ w(base ++ "id"), w(base ++ "favorite DESC,name"), w(base ++ "name COLLATE NOCASE"), w(base ++ "genre COLLATE NOCASE,name"), w(base ++ "country COLLATE NOCASE,name"), w(base ++ "favorite,name"), w(base ++ "name COLLATE NOCASE DESC"), w(base ++ "genre COLLATE NOCASE DESC,name"), w(base ++ "country COLLATE NOCASE DESC,name") };
    const s = prepare(order[if (sort >= 0 and sort < order.len) @intCast(sort) else 0], &.{.{ .n = fav }}) catch return 0;
    defer _ = sqlite3_finalize(s);
    while (true) switch (sqlite3_step(s)) {
        100 => row(sqlite3_column_int64(s, 0), sqlite3_column_text16(s, 1) orelse w(""), sqlite3_column_text16(s, 2) orelse w(""), sqlite3_column_text16(s, 3) orelse w(""), sqlite3_column_text16(s, 4) orelse w(""), @truncate(sqlite3_column_int64(s, 5))),
        101 => return 1,
        else => return 0,
    };
}

export fn getVolume() c_int {
    const s = prepare(w("SELECT volume FROM audio WHERE id=1"), &.{}) catch return 12;
    defer _ = sqlite3_finalize(s);
    if (sqlite3_step(s) != 100) return 12;
    return @intCast(std.math.clamp(sqlite3_column_int64(s, 0), 0, 100));
}
export fn saveVolume(vol: c_int) c_int {
    exec("INSERT OR REPLACE INTO audio VALUES(1,?)", &.{.{ .n = vol }}) catch return 0;
    return 1;
}
