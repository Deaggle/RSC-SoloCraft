-- Every row has the same index key, so a second account or realm is rejected.
-- Existing saves keep their original IDs, credentials and character ownership.
CREATE UNIQUE INDEX single_account ON account ((1));
CREATE UNIQUE INDEX single_realm ON realmlist ((1));
