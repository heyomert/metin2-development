-- A-51: item ID blocks held by game cores (server-src/src/db/ItemIDLedger.h). Apply to the player database before the
-- first db binary that has it starts: that db reads this table at start and does not start without it.
-- Adds one table; no existing table or row changes. Rolling back to an older pair needs nothing (it ignores the table).
-- An empty table is the right start: every core BOOTs on the first start and gets blocks above MAX(id) of each block.
CREATE TABLE IF NOT EXISTS `item_id_range` (
  `range_min` int(10) unsigned NOT NULL,
  `range_max` int(10) unsigned NOT NULL,
  `owner_ip` varchar(16) NOT NULL,
  `owner_port` smallint(5) unsigned NOT NULL,
  `role` tinyint(3) unsigned NOT NULL COMMENT '1 main, 2 spare, 3 used (never handed out again)',
  `owner_nonce` bigint(20) unsigned NOT NULL COMMENT 'boot nonce of the process that holds it',
  `updated_at` datetime NOT NULL,
  PRIMARY KEY (`range_min`),
  KEY `owner_idx` (`owner_ip`,`owner_port`)
) ENGINE=InnoDB DEFAULT CHARSET=latin1 COLLATE=latin1_swedish_ci;
