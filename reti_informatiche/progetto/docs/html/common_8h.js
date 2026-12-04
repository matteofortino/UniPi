var common_8h =
[
    [ "Request", "struct_request.html", "struct_request" ],
    [ "Command", "common_8h.html#a2afce0a47a93eee73a314d53e4890153", [
      [ "CMD_UNKNOWN", "common_8h.html#a2afce0a47a93eee73a314d53e4890153a59c51f88aeda3ea6351f01c9c70b9ac7", null ],
      [ "CMD_REGISTER", "common_8h.html#a2afce0a47a93eee73a314d53e4890153a8bf0c0bd99c5e66992fbe791c7d557b0", null ],
      [ "CMD_STORED", "common_8h.html#a2afce0a47a93eee73a314d53e4890153a5c0d6a7958da1b852f2a224c5902634c", null ],
      [ "CMD_PUT", "common_8h.html#a2afce0a47a93eee73a314d53e4890153a38fa335acc4f2bc115476ffa52d2f804", null ],
      [ "CMD_GET", "common_8h.html#a2afce0a47a93eee73a314d53e4890153a45c21ca83f2e20fbfd255d9c23552b48", null ],
      [ "CMD_LIST", "common_8h.html#a2afce0a47a93eee73a314d53e4890153a3e98c17356a41ea6840cd0241211d99d", null ],
      [ "CMD_UPLOAD", "common_8h.html#a2afce0a47a93eee73a314d53e4890153a4c0b6f89a5b863c2018575337156e873", null ],
      [ "CMD_DOWNLOAD", "common_8h.html#a2afce0a47a93eee73a314d53e4890153ab4b81de3deb1ea7fcc043e2ae34ca91c", null ]
    ] ],
    [ "EndpointRole", "common_8h.html#ac43965384f19d812962428d158d46865", [
      [ "ROLE_COORDINATOR_NEW", "common_8h.html#ac43965384f19d812962428d158d46865ad0d916eb38a91dfe5cd4842360c97112", null ],
      [ "ROLE_COORDINATOR_STORAGE", "common_8h.html#ac43965384f19d812962428d158d46865a590019bd390bdeb6ba24202d32a12b04", null ],
      [ "ROLE_STORAGE", "common_8h.html#ac43965384f19d812962428d158d46865a467f9c025a7eb337e19ed87725726347", null ]
    ] ],
    [ "IoStatus", "common_8h.html#a22b8eeb2c6b4821d8d6f5b4e3b1a8ce9", [
      [ "IO_OK", "common_8h.html#a22b8eeb2c6b4821d8d6f5b4e3b1a8ce9aa6b41a08abdf8420fc2b364bd34be652", null ],
      [ "IO_EOF", "common_8h.html#a22b8eeb2c6b4821d8d6f5b4e3b1a8ce9a152fa4fc68e4ce306ce252d8033eb4d8", null ],
      [ "IO_ERR", "common_8h.html#a22b8eeb2c6b4821d8d6f5b4e3b1a8ce9a797c479165a055a4dc7775b8b6e8630a", null ],
      [ "IO_LINE_TOO_LONG", "common_8h.html#a22b8eeb2c6b4821d8d6f5b4e3b1a8ce9a6a52496c4c9a6bd2cc48bd1bf5b8d694", null ],
      [ "IO_BAD_CHAR", "common_8h.html#a22b8eeb2c6b4821d8d6f5b4e3b1a8ce9a4c4c18a7a9e2cc3b42e01604b0f2eed5", null ],
      [ "IO_BAD_PARAM", "common_8h.html#a22b8eeb2c6b4821d8d6f5b4e3b1a8ce9a13dc993d5dd6eba9afefb888270226db", null ]
    ] ],
    [ "ProtocolError", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737", [
      [ "PROTO_OK", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737a579bdbc8d58b3dc8d402158a36ff8490", null ],
      [ "PROTO_ERR_BAD_REQUEST", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737a567e2c4836b17fc7c436ae9c7464528e", null ],
      [ "PROTO_ERR_INVALID_NAME", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737abd31eb5b24134e176688fa80d0f25356", null ],
      [ "PROTO_ERR_INVALID_SIZE", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737a1f37ec2ed8a6cdf2f602cc1692778f51", null ],
      [ "PROTO_ERR_INVALID_PORT", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737a5e7a134ea332e9ddee66c555f938653b", null ],
      [ "PROTO_ERR_NO_STORAGE", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737abbb67240ce07931fb1d415f1af4a682e", null ],
      [ "PROTO_ERR_FILE_EXISTS", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737ae7ed88a8b7d8091b62859ac40e91f75f", null ],
      [ "PROTO_ERR_NOT_FOUND", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737af38ff1ca790b286e489f3f1abe9d1bd1", null ],
      [ "PROTO_ERR_IO", "common_8h.html#acf3b9efa3978a6d6a9fd6d911ec8e737ae07ac411199e4549b550d138f469f9a5", null ]
    ] ],
    [ "parse_port", "common_8h.html#aaa1e1de967b10fbe0c1aaabfaf385c3e", null ],
    [ "parse_request", "common_8h.html#a849622a7c571c64018ca447308aaed57", null ],
    [ "parse_uint_bounded", "common_8h.html#a9f3df941b75864ba54341b5920531b97", null ],
    [ "protocol_error_str", "common_8h.html#aeb978ce3d3096dc05dcd5db27dbab8cb", null ],
    [ "split_fields", "common_8h.html#a6f8fbe5bf87d3dd01ac7f1c05519acca", null ],
    [ "validate_remote_name", "common_8h.html#aaf5b80367c2dc942dd131d45db1faa04", null ]
];