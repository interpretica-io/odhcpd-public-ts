# odhcpd-public-ts

A test suite for **odhcpd**, the OpenWrt DHCP/DHCPv6/RA server and relay,
built on the [Test Environment](https://github.com/interpretica-io/test-environment)
(TE). It brings the real server up and drives DHCPv6 at it over the network,
natively through TE and the tsf-* modules — no shell client, no `ip` command
at test time.

## What it does

The DUT is upstream odhcpd (`master`), built on the Test Agent with its
dependency chain (json-c, libubox, ubus, libnl-tiny, uci) and
`-DUBUS=1 -DDHCPV4_SUPPORT=1`, optionally under AddressSanitizer and
UndefinedBehaviorSanitizer.

The suite:

- creates an isolated veth link through the Configurator (`tapi_cfg_base`,
  `tapi_cfg_sys`), rolled back automatically;
- starts odhcpd together with `ubusd` and a small fake-netifd ubus provider
  (odhcpd reads its servable IPv6 prefix from netifd's ubus state) as
  `tapi_job` processes, capturing odhcpd's stderr;
- builds DHCPv6 messages on the engine and sends them from an RPC UDP socket
  on the agent (`rcf_rpc`/`tapi_rpc`), reading the reply back.

### Group: `serve`

`serve_live` drives DHCPv6 at odhcpd and checks that it serves and stays up:

| Iteration | What it sends | Expected |
|---|---|---|
| `valid` | a well-formed SOLICIT | an ADVERTISE with an address |
| `truncated_opt` | a SOLICIT with an option header past the end | odhcpd stays up |
| `bad_optlen` | a SOLICIT with an oversized option length | odhcpd stays up |
| `empty_ia` | a SOLICIT with a zero-length IA | odhcpd stays up |
| `recover` | a valid SOLICIT again | an ADVERTISE with an address |

## How it works

Each test is a C program on the engine; everything that touches the DUT runs
on the IUT Test Agent through TE:

| Task | How |
|---|---|
| Run odhcpd, ubusd, fake-netifd | `tapi_job` / `tapi_devtool_run` |
| veth link, addresses, sysctl | Configurator (`tapi_cfg_base`, `tapi_cfg_sys`) |
| Send/receive DHCPv6 | RPC UDP socket (`tapi_rpc`) |
| Build/parse packets | engine-side C (`tsapi_dhcpv6`) |

## Running

TE cloned next to this repository:

```
git clone https://github.com/interpretica-io/test-environment ../test-environment
./scripts/run.sh docker guess --cfg=localhost
```

The first run builds TE, the dependency chain and odhcpd (about 10 minutes);
later runs reuse the caches. The run needs a privileged container (the netns
and veth bring-up) and passwordless sudo for the agent.

## Layout

```
odhcpd-public-ts/
├── odhcpd-public-ts/         # TE test sources
│   ├── prologue.c            # resolves the agent, builds odhcpd, brings up the link
│   ├── lib/                  # tsapi_odhcpd, tsapi_dhcpv6, tsapi_agent, tsapi_trace
│   └── serve/                # the serve + robustness group
├── serve-live/fake_netifd.c  # the ubus provider odhcpd reads its prefix from
├── conf/                     # rcf / cs / tester / trc / env
└── scripts/                  # run.sh, build-dut.sh, docker/
```
