-- Initial SQLite schema for a TrinityCore 3.3.5a authentication snapshot.

CREATE TABLE account (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    username TEXT COLLATE NOCASE NOT NULL DEFAULT '',
    salt BLOB NOT NULL CHECK (length(salt) = 32),
    verifier BLOB NOT NULL CHECK (length(verifier) = 32),
    session_key_auth BLOB CHECK (length(session_key_auth) = 40),
    session_key_bnet BLOB CHECK (length(session_key_bnet) <= 64),
    totp_secret BLOB CHECK (length(totp_secret) <= 128),
    email TEXT COLLATE NOCASE NOT NULL DEFAULT '',
    reg_mail TEXT COLLATE NOCASE NOT NULL DEFAULT '',
    joindate TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    last_ip TEXT COLLATE NOCASE NOT NULL DEFAULT '127.0.0.1',
    last_attempt_ip TEXT COLLATE NOCASE NOT NULL DEFAULT '127.0.0.1',
    failed_logins INTEGER NOT NULL DEFAULT 0,
    locked INTEGER NOT NULL DEFAULT 0,
    lock_country TEXT COLLATE NOCASE NOT NULL DEFAULT '00',
    last_login TEXT,
    online INTEGER NOT NULL DEFAULT 0,
    expansion INTEGER NOT NULL DEFAULT 2,
    mutetime INTEGER NOT NULL DEFAULT 0,
    mutereason TEXT COLLATE NOCASE NOT NULL DEFAULT '',
    muteby TEXT COLLATE NOCASE NOT NULL DEFAULT '',
    locale INTEGER NOT NULL DEFAULT 0,
    os TEXT COLLATE NOCASE NOT NULL DEFAULT '',
    timezone_offset INTEGER NOT NULL DEFAULT 0,
    recruiter INTEGER NOT NULL DEFAULT 0,
    UNIQUE (username)
) STRICT;

CREATE TABLE account_access (
    AccountID INTEGER NOT NULL,
    SecurityLevel INTEGER NOT NULL,
    RealmID INTEGER NOT NULL DEFAULT -1,
    Comment TEXT COLLATE NOCASE,
    PRIMARY KEY (AccountID, RealmID)
) STRICT;

CREATE TABLE account_banned (
    id INTEGER NOT NULL DEFAULT 0,
    bandate INTEGER NOT NULL DEFAULT 0,
    unbandate INTEGER NOT NULL DEFAULT 0,
    bannedby TEXT COLLATE NOCASE NOT NULL,
    banreason TEXT COLLATE NOCASE NOT NULL,
    active INTEGER NOT NULL DEFAULT 1,
    PRIMARY KEY (id, bandate)
) STRICT;

CREATE TABLE account_muted (
    guid INTEGER NOT NULL DEFAULT 0,
    mutedate INTEGER NOT NULL DEFAULT 0,
    mutetime INTEGER NOT NULL DEFAULT 0,
    mutedby TEXT COLLATE NOCASE NOT NULL,
    mutereason TEXT COLLATE NOCASE NOT NULL,
    PRIMARY KEY (guid, mutedate)
) STRICT;

CREATE TABLE autobroadcast (
    realmid INTEGER NOT NULL DEFAULT -1,
    id INTEGER NOT NULL,
    weight INTEGER DEFAULT 1,
    text TEXT COLLATE NOCASE NOT NULL,
    PRIMARY KEY (id, realmid)
) STRICT;

CREATE TABLE build_auth_key (
    build INTEGER NOT NULL,
    platform TEXT NOT NULL,
    arch TEXT NOT NULL,
    type TEXT NOT NULL,
    key BLOB NOT NULL CHECK (length(key) = 16),
    PRIMARY KEY (build, platform, arch, type)
) STRICT;

CREATE TABLE build_executable_hash (
    build INTEGER NOT NULL,
    platform TEXT NOT NULL,
    executableHash BLOB NOT NULL CHECK (length(executableHash) = 20),
    PRIMARY KEY (build, platform)
) STRICT;

CREATE TABLE build_info (
    build INTEGER NOT NULL,
    majorVersion INTEGER,
    minorVersion INTEGER,
    bugfixVersion INTEGER,
    hotfixVersion TEXT COLLATE NOCASE,
    PRIMARY KEY (build)
) STRICT;

CREATE TABLE ip_banned (
    ip TEXT COLLATE NOCASE NOT NULL DEFAULT '127.0.0.1',
    bandate INTEGER NOT NULL,
    unbandate INTEGER NOT NULL,
    bannedby TEXT COLLATE NOCASE NOT NULL DEFAULT '[Console]',
    banreason TEXT COLLATE NOCASE NOT NULL DEFAULT 'no reason',
    PRIMARY KEY (ip, bandate)
) STRICT;

CREATE TABLE logs (
    time INTEGER NOT NULL,
    realm INTEGER NOT NULL,
    type TEXT COLLATE NOCASE NOT NULL,
    level INTEGER NOT NULL DEFAULT 0,
    string TEXT COLLATE NOCASE
) STRICT;

CREATE TABLE logs_ip_actions (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    account_id INTEGER NOT NULL,
    -- Decimal text preserves unsigned GUIDs above the signed 64-bit range.
    character_guid TEXT NOT NULL,
    realm_id INTEGER NOT NULL DEFAULT 0,
    type INTEGER NOT NULL,
    ip TEXT COLLATE NOCASE NOT NULL DEFAULT '127.0.0.1',
    systemnote TEXT COLLATE NOCASE,
    unixtime INTEGER NOT NULL,
    time TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    comment TEXT COLLATE NOCASE
) STRICT;

CREATE TABLE rbac_account_permissions (
    accountId INTEGER NOT NULL,
    permissionId INTEGER NOT NULL,
    granted INTEGER NOT NULL DEFAULT 1,
    realmId INTEGER NOT NULL DEFAULT -1,
    PRIMARY KEY (accountId, permissionId, realmId),
    FOREIGN KEY (accountId) REFERENCES account (id) ON DELETE CASCADE,
    FOREIGN KEY (permissionId) REFERENCES rbac_permissions (id) ON DELETE CASCADE
) STRICT;

CREATE INDEX rbac_account_permissions_permissionId ON rbac_account_permissions (permissionId);

CREATE TABLE rbac_default_permissions (
    secId INTEGER NOT NULL,
    permissionId INTEGER NOT NULL,
    realmId INTEGER NOT NULL DEFAULT -1,
    PRIMARY KEY (secId, permissionId, realmId),
    FOREIGN KEY (permissionId) REFERENCES rbac_permissions (id)
) STRICT;

CREATE INDEX rbac_default_permissions_permissionId ON rbac_default_permissions (permissionId);

CREATE TABLE rbac_linked_permissions (
    id INTEGER NOT NULL,
    linkedId INTEGER NOT NULL,
    PRIMARY KEY (id, linkedId),
    FOREIGN KEY (id) REFERENCES rbac_permissions (id) ON DELETE CASCADE,
    FOREIGN KEY (linkedId) REFERENCES rbac_permissions (id) ON DELETE CASCADE
) STRICT;

CREATE INDEX rbac_linked_permissions_linkedId ON rbac_linked_permissions (linkedId);

CREATE TABLE rbac_permissions (
    id INTEGER NOT NULL DEFAULT 0,
    name TEXT COLLATE NOCASE NOT NULL,
    PRIMARY KEY (id)
) STRICT;

CREATE TABLE realmcharacters (
    realmid INTEGER NOT NULL DEFAULT 0,
    acctid INTEGER NOT NULL,
    numchars INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (realmid, acctid)
) STRICT;

CREATE INDEX realmcharacters_acctid ON realmcharacters (acctid);

CREATE TABLE realmlist (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    name TEXT COLLATE NOCASE NOT NULL DEFAULT '',
    address TEXT COLLATE NOCASE NOT NULL DEFAULT '127.0.0.1',
    localAddress TEXT COLLATE NOCASE NOT NULL DEFAULT '127.0.0.1',
    localSubnetMask TEXT COLLATE NOCASE NOT NULL DEFAULT '255.255.255.0',
    port INTEGER NOT NULL DEFAULT 8085,
    icon INTEGER NOT NULL DEFAULT 0,
    flag INTEGER NOT NULL DEFAULT 2,
    timezone INTEGER NOT NULL DEFAULT 0,
    allowedSecurityLevel INTEGER NOT NULL DEFAULT 0,
    population REAL NOT NULL DEFAULT 0,
    gamebuild INTEGER NOT NULL DEFAULT 12340,
    UNIQUE (name)
) STRICT;

CREATE TABLE secret_digest (
    id INTEGER NOT NULL,
    digest TEXT COLLATE NOCASE NOT NULL,
    PRIMARY KEY (id)
) STRICT;

CREATE TABLE updates (
    name TEXT COLLATE NOCASE NOT NULL,
    hash TEXT COLLATE NOCASE DEFAULT '',
    state TEXT COLLATE NOCASE NOT NULL DEFAULT 'RELEASED' CHECK (state IN ('RELEASED', 'ARCHIVED')),
    timestamp TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP,
    speed INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (name)
) STRICT;

CREATE TABLE updates_include (
    path TEXT COLLATE NOCASE NOT NULL,
    state TEXT COLLATE NOCASE NOT NULL DEFAULT 'RELEASED' CHECK (state IN ('RELEASED', 'ARCHIVED')),
    PRIMARY KEY (path)
) STRICT;

CREATE TABLE uptime (
    realmid INTEGER NOT NULL,
    starttime INTEGER NOT NULL DEFAULT 0,
    uptime INTEGER NOT NULL DEFAULT 0,
    maxplayers INTEGER NOT NULL DEFAULT 0,
    revision TEXT COLLATE NOCASE NOT NULL DEFAULT 'Trinitycore',
    PRIMARY KEY (realmid, starttime)
) STRICT;

CREATE VIEW vw_log_history AS
SELECT datetime(min(logs.time), 'unixepoch') AS "First Logged",
       datetime(max(logs.time), 'unixepoch') AS "Last Logged",
       count(*) AS Occurrences, realmlist.name AS Realm, logs.type, logs.level, logs.string
FROM logs LEFT JOIN realmlist ON logs.realm = realmlist.id
GROUP BY logs.string, logs.type, logs.realm;

CREATE VIEW vw_rbac AS
SELECT links.linkedId AS "Permission ID", links.id AS "Permission Group",
       ifnull(defaults.secId, 'linked') AS "Security Level", permissions.name AS Permission
FROM rbac_linked_permissions AS links
LEFT JOIN rbac_default_permissions AS defaults ON links.id = defaults.permissionId
LEFT JOIN rbac_permissions AS permissions ON links.linkedId = permissions.id;

PRAGMA user_version = 1;
