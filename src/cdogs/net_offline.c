#include "net_client.h"
#include "net_server.h"

NetClient gNetClient;
NetServer gNetServer;

void NetClientDisconnect(NetClient *n) { (void)n; }
void NetClientPoll(NetClient *n) { (void)n; }
void NetClientFlush(NetClient *n) { (void)n; }
bool NetClientIsConnected(const NetClient *n) { (void)n; return false; }
void NetClientSendMsg(NetClient *n, const GameEventType e, const void *data)
{
	(void)n;
	(void)e;
	(void)data;
}

void NetServerClose(NetServer *n) { (void)n; }
void NetServerOpen(NetServer *n, const uint16_t port) { (void)n; (void)port; }
void NetServerPoll(NetServer *n) { (void)n; }
void NetServerFlush(NetServer *n) { (void)n; }
void NetServerSendGameStartMessages(NetServer *n, const int peerId)
{
	(void)n;
	(void)peerId;
}
void NetServerSendMsg(NetServer *n, const int peerId, const GameEventType e,
                      const void *data)
{
	(void)n;
	(void)peerId;
	(void)e;
	(void)data;
}
